/* Tests of pyfloat. The fixed cases in pyfloat_cases.inc hold what Python 3.15.2 returns for float(), repr(), format(), round() and
 * the % operator (handoff/py/float_gen_tests.py wrote them); the rest are halfway, error and call-form checks written by hand.
 * The comparison with Python over the whole corpus is the replay program described in the report of Task 8, not a test. */
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "pyfloat.h"
#include "test.h"
#include "util.h"

void suite_pyfloat(void);

#include "pyfloat_cases.inc"

static jmp_buf die_jmp;

static void on_die(const char *msg)
{
    (void)msg;
    longjmp(die_jmp, 1);
}

/* Evaluate expr and check that it calls util_die. */
#define DIES(expr)                                             \
    do {                                                       \
        volatile int died_ = 0;                                \
        util_die_hook = on_die;                                \
        if (setjmp(die_jmp) == 0) {                            \
            (void)(expr);                                      \
        } else {                                               \
            died_ = 1;                                         \
        }                                                      \
        util_die_hook = NULL;                                  \
        test_check(__FILE__, __LINE__, died_, "dies: " #expr); \
    } while (0)

/* Same double: identical bits, or both NaN with the same sign bit. */
static bool same_double(double a, double b)
{
    if (isnan(a) || isnan(b)) return isnan(a) && isnan(b) && !signbit(a) == !signbit(b);
    return memcmp(&a, &b, sizeof a) == 0;
}

static void test_from_str_cases(void)
{
    for (size_t c = 0; c < sizeof from_str_cases / sizeof from_str_cases[0]; c++) {
        double got = 0;
        char *err = NULL;
        bool ok = pyfloat_from_str_n(from_str_cases[c].text, from_str_cases[c].len, &got, &err);
        CHECK(ok == !from_str_cases[c].err);
        if (ok) {
            bool same = same_double(got, from_str_cases[c].value);
            CHECK(same);
            if (!same) printf("    text \"%s\": got %s\n", from_str_cases[c].text, pyfloat_repr(got));
        } else if (err) {
            CHECK_STR_EQ(err, from_str_cases[c].msg);
        }
        free(err);
    }
    /* the NUL-terminated form reads up to the NUL, the sized form reads past it */
    double d = 0;
    char *err = NULL;
    CHECK(pyfloat_from_str("1.5", &d, NULL) && d == 1.5);
    CHECK(!pyfloat_from_str("x", &d, NULL));
    CHECK(!pyfloat_from_str_n("1\0002", 3, &d, &err));
    CHECK_STR_EQ(err, "could not convert string to float: '1\\x002'");
    free(err);
    /* a negative zero keeps its sign, and a text that fails leaves *out alone */
    d = 7;
    CHECK(pyfloat_from_str("-0", &d, NULL) && signbit(d) && d == 0);
    d = 7;
    CHECK(!pyfloat_from_str("1e", &d, NULL) && d == 7);
}

static void test_repr_cases(void)
{
    for (size_t c = 0; c < sizeof repr_cases / sizeof repr_cases[0]; c++) {
        char *got = pyfloat_repr(repr_cases[c].x);
        CHECK_STR_EQ(got, repr_cases[c].want);
        free(got);
    }
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, "x=");
    pyfloat_repr_sb(&sb, 0.1);
    pyfloat_repr_sb(&sb, -INFINITY);
    CHECK_STR_EQ(sb.s, "x=0.1-inf");
    sb_free(&sb);
}

static void test_format_cases(void)
{
    for (size_t c = 0; c < sizeof format_cases / sizeof format_cases[0]; c++) {
        char *err = NULL;
        char *got = pyfloat_try_format(format_cases[c].x, format_cases[c].spec, &err);
        CHECK((got != NULL) == !format_cases[c].err);
        if (got) {
            CHECK_STR_EQ(got, format_cases[c].want);
            free(got);
        } else if (err) {
            CHECK_STR_EQ(err, format_cases[c].want);
            free(err);
        }
    }
}

static void test_round_cases(void)
{
    for (size_t c = 0; c < sizeof round_cases / sizeof round_cases[0]; c++) {
        double got = 0;
        char *err = NULL;
        bool ok = pyfloat_try_round(round_cases[c].x, round_cases[c].n, &got, &err);
        CHECK(ok == !round_cases[c].err);
        if (ok) {
            bool same = same_double(got, round_cases[c].value);
            CHECK(same);
            if (!same) printf("    round(%s, %d): got %s\n", pyfloat_repr(round_cases[c].x), round_cases[c].n, pyfloat_repr(got));
        } else if (err) {
            CHECK_STR_EQ(err, round_cases[c].msg);
        }
        free(err);
    }
}

static void test_percent_cases(void)
{
    for (size_t c = 0; c < sizeof percent_cases / sizeof percent_cases[0]; c++) {
        char *err = NULL;
        char *got = pyfloat_try_percent(percent_cases[c].x, percent_cases[c].fmt, &err);
        CHECK((got != NULL) == !percent_cases[c].err);
        if (got) {
            CHECK_STR_EQ(got, percent_cases[c].want);
            free(got);
        } else if (err) {
            CHECK_STR_EQ(err, percent_cases[c].want);
            free(err);
        }
    }
}

/* Halfway cases written out: the exact binary value decides, and a tie goes to the even digit. */
static void check_format(double x, const char *spec, const char *want)
{
    char *got = pyfloat_format(x, spec);
    CHECK_STR_EQ(got, want);
    free(got);
}

static void test_halfway(void)
{
    check_format(0.125, ".2f", "0.12");  /* exactly half, the even 2 stays */
    check_format(0.375, ".2f", "0.38");  /* exactly half, round up to the even 8 */
    check_format(2.675, ".2f", "2.67");  /* below half in binary */
    check_format(1.005, ".2f", "1.00");  /* below half in binary */
    check_format(0.5, ".0f", "0");
    check_format(1.5, ".0f", "2");
    check_format(2.5, ".0f", "2");
    check_format(3.5, ".0f", "4");
    check_format(1e22, ".0f", "10000000000000000000000");
    check_format(1e23, ".0f", "99999999999999991611392");
    check_format(2.5, ".1g", "2");
    check_format(3.5, ".1g", "4");
    check_format(0.125, ".2g", "0.12");
    check_format(0.125, ".1e", "1.2e-01");
    check_format(9.5, ".0f", "10");
    check_format(0.95, ".1f", "0.9");   /* 0.95 is below half in binary */
    check_format(0.0625, ".3f", "0.062");
    check_format(0.5, ".0%", "50%");
    check_format(0.00125, ".1%", "0.1%");
    check_format(5e-324, ".3g", "4.94e-324");
    check_format(-0.0, ".2f", "-0.00");
    check_format(-0.0001, ".2f", "-0.00");
    check_format(-0.0001, "z.2f", "0.00");
    check_format(1.0, ".3", "1.0");
    check_format(100.0, ".3", "1e+02");
    check_format(1e16, "", "1e+16");
    check_format(123456789.0, "g", "1.23457e+08");
    check_format(0.0001, "g", "0.0001");
    check_format(0.00001, "g", "1e-05");
    check_format(10.0, "+g", "+10");
    check_format(-2.5, "6.2f", " -2.50");
    check_format(12.345, "5.1f", " 12.3");
    check_format(3.14159, "+.2f", "+3.14");
    check_format(INFINITY, "010.2f", "0000000inf");
    check_format(-INFINITY, "<8", "-inf    ");
    check_format(NAN, "+f", "+nan");
    check_format(NAN, "F", "NAN");
    check_format(1.5, "\xc3\xa9^7.1f", "\xc3\xa9\xc3\xa9" "1.5" "\xc3\xa9\xc3\xa9");
    check_format(1.5, "08.2f", "00001.50");
    check_format(-1.5, "08.2f", "-0001.50");
    check_format(1.5, "<08.2f", "1.500000");
    check_format(1.5, "*<8.2f", "1.50****");
}

static void test_rounding_values(void)
{
    CHECK(pyfloat_round(2.675, 2) == 2.67);
    CHECK(pyfloat_round(0.125, 2) == 0.12);
    CHECK(pyfloat_round(0.375, 2) == 0.38);
    CHECK(pyfloat_round(0.5, 0) == 0.0);
    CHECK(pyfloat_round(1.5, 0) == 2.0);
    CHECK(pyfloat_round(2.5, 0) == 2.0);
    CHECK(pyfloat_round(1234.5678, -2) == 1200.0);
    CHECK(pyfloat_round(2.5, -1) == 0.0);
    CHECK(pyfloat_round(15.0, -1) == 20.0);
    CHECK(pyfloat_round(25.0, -1) == 20.0);
    CHECK(pyfloat_round(0.1 + 0.2, 6) == 0.3);
    CHECK(pyfloat_round(1e300, 3) == 1e300);
    CHECK(pyfloat_round(5e-324, 324) == 5e-324);
    CHECK(pyfloat_round(5e-324, 323) == 0.0);
    CHECK(signbit(pyfloat_round(-0.0004, 3)));
    CHECK(signbit(pyfloat_round(-7.0, -400)));
    CHECK(isinf(pyfloat_round(INFINITY, 2)) && isnan(pyfloat_round(NAN, 2)));
    double d;
    char *err = NULL;
    CHECK(!pyfloat_try_round(1.5e308, -308, &d, &err));
    CHECK_STR_EQ(err, "rounded value too large to represent");
    free(err);
    DIES(pyfloat_round(1.7976931348623157e308, -308));
}

static void test_call_forms(void)
{
    /* a bad spec or format stops the program in the plain forms and returns an error in the try forms */
    DIES(pyfloat_format(1.0, "d"));
    DIES(pyfloat_format(1.0, ".f"));
    DIES(pyfloat_percent(1.0, "%d"));
    DIES(pyfloat_percent(1.0, "no conversion"));
    char *err = NULL;
    CHECK(pyfloat_try_format(1.0, "q", &err) == NULL);
    CHECK_STR_EQ(err, "Unknown format code 'q' for object of type 'float'");
    free(err);
    CHECK(pyfloat_try_format(1.0, "q", NULL) == NULL);
    CHECK(pyfloat_try_percent(1.0, "%d", NULL) == NULL);
    /* valid Python that pyfloat leaves out is an error, not a guess */
    CHECK(pyfloat_try_format(1234.5, ",.2f", NULL) == NULL);
    CHECK(pyfloat_try_format(1234.5, "_.2f", NULL) == NULL);
    CHECK(pyfloat_try_format(1234.5, "n", NULL) == NULL);
    CHECK(pyfloat_try_percent(1.0, "%*f", NULL) == NULL);
    CHECK(pyfloat_try_percent(1.0, "%s", NULL) == NULL);
    CHECK(pyfloat_try_format(1.0, "200000000f", NULL) == NULL);
    /* the _sb forms append */
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, "[");
    pyfloat_format_sb(&sb, 0.125, ".2f");
    sb_puts(&sb, "|");
    pyfloat_percent_sb(&sb, 0.125, "%.8f");
    sb_puts(&sb, "]");
    CHECK_STR_EQ(sb.s, "[0.12|0.12500000]");
    sb_free(&sb);
    /* the survey forms of the tools */
    char *s = pyfloat_percent(2.5, "% f");
    CHECK_STR_EQ(s, " 2.500000");
    free(s);
    s = pyfloat_percent(1.0 / 3.0, "%.17g");
    CHECK_STR_EQ(s, "0.33333333333333331");
    free(s);
}

void suite_pyfloat(void)
{
    test_from_str_cases();
    test_repr_cases();
    test_format_cases();
    test_round_cases();
    test_percent_cases();
    test_halfway();
    test_rounding_values();
    test_call_forms();
}
