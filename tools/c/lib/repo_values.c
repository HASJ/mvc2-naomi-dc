/* repo_values: see repo_values.h. */
#include "repo_values.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gen_stamp.h"
#include "input_log.h"
#include "shot_hit_priv.h"

#define DOMAIN_REACH "repo_reach"
#define DOMAIN_HITWORK "repo_hitwork"

static char *make_key(const char *name)
{
    const char *root = ct_repo_index_root();
    char *norm = input_log_normalize(root ? root : ""), *key;
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s|%s", norm, name);
    key = sb_take(&sb);
    free(norm);
    return key;
}

static void format_reach(bool found, const CtReach *r, char *out, size_t cap)
{
    if (!found) snprintf(out, cap, "-");
    else snprintf(out, cap, "%016llx/%d", (unsigned long long)r->bits, r->neg ? 1 : 0);
}

void repo_values_note_reach(const char *name, bool found, const CtReach *reach)
{
    char *key, value[64];
    if (!input_log_active()) return;
    key = make_key(name);
    format_reach(found, reach, value, sizeof value);
    input_log_note_value(DOMAIN_REACH, key, value);
    free(key);
}

void repo_values_note_hit_work(const char *name, bool found)
{
    char *key;
    if (!input_log_active()) return;
    key = make_key(name);
    input_log_note_value(DOMAIN_HITWORK, key, found ? "1" : "0");
    free(key);
}

/* The index the checks use: built from the root of the entry being checked, kept while the files it scanned stay as they
 * were (snapshot: the stamp text of what the scan read, checked at the start of every gen_stamp check). It is not the
 * index of the page build, which is never rebuilt in a process. */
static _Thread_local struct {
    char *root;
    CtRepoIndex *idx;
    char *snapshot;
} memo;
static _Thread_local bool validating;
static _Thread_local unsigned validated_run; /* the check run (input_log_check_run_serial) in which the memo was last found current */

static void drop(void)
{
    ct_repo_index_free(memo.idx);
    free(memo.root);
    free(memo.snapshot);
    memset(&memo, 0, sizeof memo);
}

void repo_values_validate(void)
{
    bool current;
    unsigned run = input_log_check_run_serial();
    if (validating || !memo.idx) return;
    /* inside a check run the disk does not change, so the files the index scanned are checked once, not at every stamp */
    if (run && validated_run == run) return;
    validating = true;
    current = gen_stamp_text_current(memo.snapshot);
    validating = false;
    if (!current) drop();
    else validated_run = run;
}

static CtRepoIndex *check_index(const char *root)
{
    if (memo.idx && !strcmp(memo.root, root)) return memo.idx;
    drop();
    memo.root = util_xstrdup(root);
    memo.idx = ct_repo_index_new(root);
    memo.snapshot = gen_stamp_to_text(ct_repo_index_reads(memo.idx));
    return memo.idx;
}

/* key "<root>|<name>": the root is everything before the last bar. */
static bool split_key(const char *key, char **root, const char **name)
{
    const char *bar = strrchr(key, '|');
    if (!bar) return false;
    *root = util_xstrndup(key, (size_t)(bar - key));
    *name = bar + 1;
    return true;
}

static bool eval_reach(const char *key, char *out, size_t cap)
{
    char *root;
    const char *name;
    CtReach r;
    bool found;
    if (!split_key(key, &root, &name)) return false;
    found = ct_repo_index_touches(check_index(root), name, &r);
    format_reach(found, &r, out, cap);
    free(root);
    return true;
}

static bool eval_hit_work(const char *key, char *out, size_t cap)
{
    char *root;
    const char *name;
    if (!split_key(key, &root, &name)) return false;
    snprintf(out, cap, "%d", sh_hit_work_set_search(check_index(root), name) ? 1 : 0);
    free(root);
    return true;
}

void repo_values_register(void)
{
    input_log_value_register(DOMAIN_REACH, eval_reach);
    input_log_value_register(DOMAIN_HITWORK, eval_hit_work);
}
