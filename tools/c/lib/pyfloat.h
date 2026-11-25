/* pyfloat: Python's float conversions for the C port of the tools: float(str), repr(float), format(float, spec), round(float, n)
 * and the % operator on one float. Every conversion is exact (a big integer, no strtod and no printf), so the results are the
 * ones Python gives, including the halfway cases (format(0.125, ".2f") is "0.12", round(2.675, 2) is 2.67).
 *
 * The functions that can fail come in two forms: pyfloat_try_* return false or NULL and set *err to a malloc'ed message with
 * Python's text (err may be NULL), and the plain form stops the program with util_die. Windows only, like util. */
#ifndef MVC2TOOLS_PYFLOAT_H
#define MVC2TOOLS_PYFLOAT_H

#include <stdbool.h>
#include <stddef.h>

#include "util.h"

/* float(text) for a str given as UTF-8. Leading and trailing whitespace is allowed (ASCII whitespace, and the Unicode spaces and
 * decimal digits that Python also accepts, from the tables of Python 3.15.2's Unicode 17.0), so are a sign, "_" between digits,
 * and inf, infinity and nan in any case. On a bad text it returns false and sets *err to "could not convert string to float:
 * 'text'" with Python's repr of the text. Text that is not valid UTF-8 is a bad text. */
bool pyfloat_from_str(const char *text, double *out, char **err);
bool pyfloat_from_str_n(const char *text, size_t len, double *out, char **err); /* text may hold NUL; len bytes */

/* repr(x), which is also str(x): the shortest digits that read back, "inf", "-inf", "nan", exponent form from 1e16 and below
 * 1e-4. */
char *pyfloat_repr(double x);               /* malloc'ed */
void pyfloat_repr_sb(StrBuf *sb, double x); /* appended to sb */

/* format(x, spec) for [[fill]align][sign][z][#][0][width][.precision][type], with type e, E, f, F, g, G, % or none. The digits
 * are exact and rounded half to even on the exact binary value. A spec outside this form is an error with Python's text; the
 * grouping options "," and "_" and the type "n" are valid Python but are an error here. Widths and precisions are limited to
 * 100,000,000. */
char *pyfloat_try_format(double x, const char *spec, char **err); /* malloc'ed, or NULL */
char *pyfloat_format(double x, const char *spec);

/* round(x, n) for a float x and an int n. An overflow ("rounded value too large to represent") is an error. */
bool pyfloat_try_round(double x, int n, double *out, char **err);
double pyfloat_round(double x, int n);

/* fmt % x for one float conversion in fmt: %[flags][width][.precision]type with flags "-+ 0#", type e, E, f, F, g or G, and
 * "%%" and literal text around it. Other conversions (%d, %s, %*f) and a count of conversions other than one are errors. */
char *pyfloat_try_percent(double x, const char *fmt, char **err); /* malloc'ed, or NULL */
char *pyfloat_percent(double x, const char *fmt);

/* The same, appended to sb (the plain forms: a bad spec or format stops the program). */
void pyfloat_format_sb(StrBuf *sb, double x, const char *spec);
void pyfloat_percent_sb(StrBuf *sb, double x, const char *fmt);

#endif
