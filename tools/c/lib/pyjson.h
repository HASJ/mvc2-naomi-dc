/* pyjson: Python's json module (json.loads, json.dumps and == on the loaded values) for the C port of the tools.
 *
 * Strings are UTF-8 bytes with a length, so \u0000 survives. Integers are int64_t. Where Python would make a big int
 * the loader returns an error, and where Python keeps a lone surrogate in a str the loader returns an error too (see
 * pyjson_loads). An object keeps its keys in insertion order, as a Python dict does. Windows only, like util. */
#ifndef MVC2TOOLS_PYJSON_H
#define MVC2TOOLS_PYJSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    PYJSON_NULL,
    PYJSON_BOOL,
    PYJSON_INT,
    PYJSON_FLOAT,
    PYJSON_STRING,
    PYJSON_ARRAY,
    PYJSON_OBJECT
} PyJsonType;

typedef struct PyJson PyJson;

/* ---- builders: every new_ call returns a value the caller owns; an array or object takes ownership of what it is given ---- */

PyJson *pyjson_new_null(void);
PyJson *pyjson_new_bool(bool b);
PyJson *pyjson_new_int(int64_t i);
PyJson *pyjson_new_float(double d);
PyJson *pyjson_new_string(const char *s, size_t len); /* copies len bytes, which may hold NUL */
PyJson *pyjson_new_cstr(const char *s);               /* copies a NUL-terminated string */
PyJson *pyjson_new_array(void);
PyJson *pyjson_new_object(void);

void pyjson_free(PyJson *v);              /* frees v and everything below it; NULL is allowed */
PyJson *pyjson_copy(const PyJson *v);     /* a deep copy */

/* ---- getters: a getter called on the wrong type stops the program with util_die ---- */

PyJsonType pyjson_type(const PyJson *v);
bool pyjson_get_bool(const PyJson *v);
int64_t pyjson_get_int(const PyJson *v);
double pyjson_get_float(const PyJson *v);
const char *pyjson_get_str(const PyJson *v); /* NUL-terminated after pyjson_get_strlen bytes */
size_t pyjson_get_strlen(const PyJson *v);

size_t pyjson_arr_len(const PyJson *arr);
PyJson *pyjson_arr_get(const PyJson *arr, size_t i); /* dies when i is out of range */
void pyjson_arr_append(PyJson *arr, PyJson *item);

size_t pyjson_obj_len(const PyJson *obj);
/* obj[key] = val. An existing key keeps its place and takes the new value (the old one is freed). */
void pyjson_obj_set(PyJson *obj, const char *key, PyJson *val);
void pyjson_obj_set_n(PyJson *obj, const char *key, size_t keylen, PyJson *val);
PyJson *pyjson_obj_get(const PyJson *obj, const char *key); /* NULL when absent */
PyJson *pyjson_obj_get_n(const PyJson *obj, const char *key, size_t keylen);
bool pyjson_obj_del(PyJson *obj, const char *key); /* del obj[key]; false when absent; a later set goes to the end */
/* The i-th entry in insertion order. */
const char *pyjson_obj_key(const PyJson *obj, size_t i);
size_t pyjson_obj_keylen(const PyJson *obj, size_t i);
PyJson *pyjson_obj_val(const PyJson *obj, size_t i);

/* ---- json.loads ---- */

/* json.loads(text) on a str given as UTF-8. Returns the value, or NULL with *err set to a malloc'ed message (err may be
 * NULL). Syntax errors carry Python's JSONDecodeError text, for example
 * "Expecting value: line 1 column 1 (char 0)", where char counts code points. The differences from Python:
 *  - a number that does not fit in int64_t is an error ("Number out of int64 range: ..."), where Python makes a big int;
 *  - a lone surrogate escape (\ud800 not followed by a low surrogate, or a low one alone) is an error ("Lone
 *    surrogate escape is not supported: ...", position of its backslash), where Python keeps it;
 *    both of these are reported only when the text has no syntax error, so a text that Python rejects gets Python's message;
 *  - text that is not valid UTF-8 is an error ("Invalid UTF-8 at byte N");
 *  - nesting deeper than 1000 levels is an error ("maximum recursion depth exceeded ...").
 * A NaN read from a "NaN" literal is Python's one shared NaN object, so pyjson_equal treats two of them inside arrays or
 * objects as equal (the identity shortcut of list and dict comparison), and a bare NaN is unequal to everything. */
PyJson *pyjson_loads(const char *text, size_t len, char **err);

/* ---- json.dumps ---- */

/* json.dumps(v, indent=..., sort_keys=..., ensure_ascii=...) as a malloc'ed string. indent is -1 for None. Without an
 * indent the separators are ", " and ": ", with one they are "," plus a newline and ": ". An empty array or object is
 * [] or {}. Floats print as float.__repr__, and inf, -inf and nan as Infinity, -Infinity and NaN. */
char *pyjson_dumps(const PyJson *v, int indent, bool sort_keys, bool ensure_ascii);

/* ---- == ---- */

/* a == b as Python compares two loaded values: object order is ignored, 1 == 1.0 and True == 1 hold, and NaN differs from
 * everything (see pyjson_loads for the one exception inside containers). */
bool pyjson_equal(const PyJson *a, const PyJson *b);

#endif
