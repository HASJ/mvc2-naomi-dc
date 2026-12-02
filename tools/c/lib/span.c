/* Timing spans behind MVC2_TIMING; see span.h. */
#include "span.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define SPAN_MAX_DEPTH 32

enum { OFF_UNKNOWN = 0, OFF = 1, ON = 2 };

static atomic_int state = OFF_UNKNOWN;
static atomic_flag loading = ATOMIC_FLAG_INIT;
static atomic_flag warned = ATOMIC_FLAG_INIT;
static char timing_path[MAX_PATH];
static double ticks_per_ms;

typedef struct {
    const char *name;
    LONGLONG start;
} Open;

static _Thread_local Open stack[SPAN_MAX_DEPTH];
static _Thread_local int depth; /* spans open, those past SPAN_MAX_DEPTH included */

static LONGLONG now(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

/* One stderr line per process for the first failure; later ones stay silent. */
static void warn_once(const char *what, const char *path)
{
    if (atomic_flag_test_and_set_explicit(&warned, memory_order_relaxed)) return;
    fprintf(stderr, "span: %s: %s\n", what, path);
}

/* Reads MVC2_TIMING; the caller holds `loading`. */
static void load_locked(void)
{
    const char *v = getenv("MVC2_TIMING");
    if (v && *v && strlen(v) < sizeof timing_path) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        ticks_per_ms = (double)f.QuadPart / 1000.0;
        snprintf(timing_path, sizeof timing_path, "%s", v);
        atomic_store_explicit(&state, ON, memory_order_release);
    } else {
        if (v && *v) warn_once("MVC2_TIMING path too long", v);
        atomic_store_explicit(&state, OFF, memory_order_release);
    }
}

void span_reload(void)
{
    depth = 0; /* a reload is a clean start for this thread */
    while (atomic_flag_test_and_set_explicit(&loading, memory_order_acquire)) Sleep(0);
    load_locked();
    atomic_flag_clear_explicit(&loading, memory_order_release);
}

/* The one branch of a disabled call: a known state is a single load. */
static bool active(void)
{
    int s = atomic_load_explicit(&state, memory_order_acquire);
    if (s == OFF_UNKNOWN) {
        while (atomic_flag_test_and_set_explicit(&loading, memory_order_acquire)) Sleep(0);
        if (atomic_load_explicit(&state, memory_order_acquire) == OFF_UNKNOWN) load_locked(); /* one thread reads it */
        atomic_flag_clear_explicit(&loading, memory_order_release);
        s = atomic_load_explicit(&state, memory_order_acquire);
    }
    return s == ON;
}

bool span_enabled(void)
{
    return active();
}

/* One line, appended with one WriteFile on a handle opened for append, so lines of two processes do not mix.
 * Only a long name is cut, so the line keeps its three fields: the name is bounded to 600 bytes, and the depth
 * (at most 11 characters), the tabs and the ms (at most 316 characters for any double) fit the rest of the line. */
static void write_line(int d, const char *name, double ms)
{
    char line[1024];
    DWORD done;
    HANDLE h;
    int n = snprintf(line, sizeof line, "%d\t%.600s\t%.3f\n", d, name, ms);
    if (n <= 0 || (size_t)n >= sizeof line) return; /* cannot happen with the bounds above */
    h = CreateFileA(timing_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        warn_once("cannot open the MVC2_TIMING file", timing_path);
        return;
    }
    if (!WriteFile(h, line, (DWORD)n, &done, NULL)) warn_once("cannot write the MVC2_TIMING file", timing_path);
    CloseHandle(h);
}

void span_begin(const char *name)
{
    if (!active()) return;
    if (depth < SPAN_MAX_DEPTH) {
        stack[depth].name = name;
        stack[depth].start = now();
    }
    depth++;
}

void span_end(void)
{
    LONGLONG t;
    if (!active() || depth <= 0) return;
    t = now();
    depth--;
    if (depth < SPAN_MAX_DEPTH) write_line(depth, stack[depth].name, (double)(t - stack[depth].start) / ticks_per_ms);
}

void span_note(const char *name, double ms)
{
    if (!active()) return;
    write_line(depth, name, ms);
}
