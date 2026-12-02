/* span: timing spans for the tools, switched on by the environment variable MVC2_TIMING.
 *
 * When MVC2_TIMING names a file, every span_end (and span_note) appends one line to it,
 * "<depth>\t<name>\t<ms with 3 decimals>\n", depth 0 for the outermost span. The file is opened per
 * line in append mode and written with one call, so two processes may share it. Spans nest up to 32
 * deep per thread; a span opened deeper is not recorded. Without the variable every call is a no-op
 * costing one branch. The variable is read at the first call; span_reload reads it again. */
#ifndef MVC2TOOLS_SPAN_H
#define MVC2TOOLS_SPAN_H

#include <stdbool.h>

/* Start a span. name must stay valid until the matching span_end. */
void span_begin(const char *name);
/* End the innermost open span of this thread and write its line; an end with no open span does nothing. */
void span_end(void);
/* True when MVC2_TIMING names a file. */
bool span_enabled(void);
/* Write the line of a span that was measured elsewhere, at the depth of the open spans. */
void span_note(const char *name, double ms);
/* Read MVC2_TIMING again (the tests set and unset it inside one process). */
void span_reload(void);

#endif
