/* Tests of span: the timing spans that MVC2_TIMING turns on. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "span.h"
#include "test.h"

void suite_span(void);

static char path[512];

/* The whole file as text, "" when it does not exist; at most 4095 bytes. */
static const char *slurp(void)
{
    static char buf[4096];
    FILE *f = fopen(path, "rb");
    size_t n = 0;
    if (f) {
        n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
    }
    buf[n] = 0;
    return buf;
}

/* Fields of line i (0-based) of text: depth, name and ms; false when the line is missing or malformed. */
static bool line_fields(const char *text, int i, int *depth, char *name, double *ms)
{
    const char *p = text;
    char *end;
    while (i-- > 0) {
        p = strchr(p, '\n');
        if (!p) return false;
        p++;
    }
    if (!*p) return false;
    *depth = (int)strtol(p, &end, 10);
    if (end == p || *end != '\t') return false;
    p = end + 1;
    end = strchr(p, '\t');
    if (!end) return false;
    size_t len = (size_t)(end - p);
    if (len > 31) len = 31; /* the callers keep name[32] */
    memcpy(name, p, len);
    name[len] = 0;
    p = end + 1;
    *ms = strtod(p, &end);
    /* exactly three decimals, then the line end */
    return end != p && end[0] == '\n' && end[-4] == '.';
}

static void use_file(void)
{
    snprintf(path, sizeof path, "%s/span_timing.txt", test_tmp());
    remove(path);
    _putenv_s("MVC2_TIMING", path);
    span_reload();
}

static void use_nothing(void)
{
    _putenv_s("MVC2_TIMING", ""); /* an empty value removes the variable */
    span_reload();
}

static void test_nested(void)
{
    const char *t;
    int depth = -1;
    char name[32];
    double ms = -1;
    use_file();
    CHECK(span_enabled());
    span_begin("a");
    span_begin("b");
    span_end();
    span_end();
    t = slurp();
    CHECK(line_fields(t, 0, &depth, name, &ms));
    CHECK_INT_EQ(depth, 1);
    CHECK_STR_EQ(name, "b");
    CHECK(ms >= 0);
    CHECK(line_fields(t, 1, &depth, name, &ms));
    CHECK_INT_EQ(depth, 0);
    CHECK_STR_EQ(name, "a");
    CHECK(ms >= 0);
    CHECK(!line_fields(t, 2, &depth, name, &ms)); /* exactly two lines */
    CHECK(strchr(t, '\r') == NULL);
    use_nothing();
}

static void test_disabled(void)
{
    use_file();
    use_nothing();
    CHECK(!span_enabled());
    span_begin("a");
    span_begin("b");
    span_note("n", 1.5);
    span_end();
    span_end();
    span_end(); /* an unmatched end is harmless */
    CHECK_STR_EQ(slurp(), "");
    CHECK(!span_enabled());
}

static void test_note_and_depth(void)
{
    const char *t;
    int depth = -1;
    char name[32];
    double ms = -1;
    use_file();
    span_note("top", 2.0);
    span_begin("outer");
    span_note("in", 12.3456);
    span_end();
    t = slurp();
    CHECK(line_fields(t, 0, &depth, name, &ms));
    CHECK_INT_EQ(depth, 0);
    CHECK_STR_EQ(name, "top");
    CHECK(ms == 2.0);
    CHECK(line_fields(t, 1, &depth, name, &ms));
    CHECK_INT_EQ(depth, 1); /* a note sits inside the open span */
    CHECK_STR_EQ(name, "in");
    CHECK(ms > 12.3455 && ms < 12.3465 /* rounded to three decimals */);
    CHECK(line_fields(t, 2, &depth, name, &ms));
    CHECK_INT_EQ(depth, 0);
    CHECK_STR_EQ(name, "outer");
    use_nothing();
}

static void test_measures_time(void)
{
    const char *t;
    int depth;
    char name[32];
    double ms = -1;
    use_file();
    span_begin("sleep");
    Sleep(30);
    span_end();
    t = slurp();
    CHECK(line_fields(t, 0, &depth, name, &ms));
    CHECK(ms >= 20 && ms < 5000);
    use_nothing();
}

static void test_deep(void)
{
    const char *t;
    int depth = -1, lines = 0;
    char name[32];
    double ms;
    use_file();
    for (int i = 0; i < 40; i++) span_begin("d"); /* beyond 32 deep: the extra spans are not recorded */
    for (int i = 0; i < 40; i++) span_end();
    span_begin("after");
    span_end();
    t = slurp();
    while (line_fields(t, lines, &depth, name, &ms)) lines++;
    CHECK_INT_EQ(lines, 33); /* 32 recorded nested spans, then "after" */
    CHECK(line_fields(t, 32, &depth, name, &ms));
    CHECK_STR_EQ(name, "after");
    CHECK_INT_EQ(depth, 0); /* the stack came back to the top */
    use_nothing();
}

static void test_long_name(void)
{
    char name[800];
    const char *t;
    size_t len;
    use_file();
    memset(name, 'x', sizeof name - 1);
    name[sizeof name - 1] = 0;
    span_note(name, 0.5);
    t = slurp();
    len = strlen(t);
    CHECK_INT_EQ(len, 2 + 600 + 1 + 5 + 1); /* "0\t", the name cut to 600, "\t", "0.500", newline: three fields kept */
    CHECK_STR_EQ(t + len - 7, "\t0.500\n");
    use_nothing();
}

void suite_span(void)
{
    /* The suite owns MVC2_TIMING while it runs and gives the process's own value back. */
    const char *old = getenv("MVC2_TIMING");
    char *saved = old ? strdup(old) : NULL;
    test_nested();
    test_disabled();
    test_note_and_depth();
    test_measures_time();
    test_deep();
    test_long_name();
    _putenv_s("MVC2_TIMING", saved ? saved : ""); /* an empty value removes it */
    free(saved);
    span_reload();
}
