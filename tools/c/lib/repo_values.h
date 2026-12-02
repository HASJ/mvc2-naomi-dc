/* repo_values: the values a build takes from the repository index (code_timing_interp.c), noted in the input log as V
 * entries instead of the 856 files the index scans, and computed again when a stamp is checked.
 *
 * The page build asks the index two things: the parameters a name reaches (ct_repo_touches) and whether the routines
 * reachable from a name name hit_work_set (shot_hit_reg.c). Both answers are a function of the definitions of the names in
 * the whole source tree, merged by name (the static jump_atck of 58 characters is one name), so what a stamp keeps is the
 * answer, not the files: an edit that leaves the answers as they were leaves the stamp current.
 *
 * Domains and keys: `repo_reach` and `repo_hitwork`, key "<root>|<name>" with root normalised as input_log_normalize does.
 * repo_reach value: "<bits as 16 hex digits>/<neg 0 or 1>", or "-" when the index has no such name. repo_hitwork: 0 or 1. */
#ifndef MVC2TOOLS_REPO_VALUES_H
#define MVC2TOOLS_REPO_VALUES_H

#include <stdbool.h>

#include "code_timing_priv.h"

/* Called by the lookups: note the value in every log pushed (nothing when none is). */
void repo_values_note_reach(const char *name, bool found, const CtReach *reach);
void repo_values_note_hit_work(const char *name, bool found);

/* For gen_stamp: register the evaluators of the two domains with input_log_value_register; and drop the index built for
 * the checks when a file it scanned has changed since (called at the start of each check). */
void repo_values_register(void);
void repo_values_validate(void);

#endif
