/* src_stage: see src_stage.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "backup_git.h"
#include "pyfloat.h"
#include "sha256.h"
#include "src_stage.h"

const char *const src_stage_kinds[SRC_STAGE_N_KINDS] = {"assist", "unison", "counter", "offset",
                                                        "type",   "timer",  "prop",    "nml"};

static bool fail_os(SrcPatchErr *err, const char *what, const char *path)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "cannot %s %s", what, path);
    err->type = "OSError";
    err->msg = sb_take(&sb);
    return false;
}

static void clear_err(SrcPatchErr *err)
{
    err->type = NULL;
    err->msg = NULL;
}

/* ---- SrcOp ---- */

char *src_stage_op_describe(const SrcOp *op)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s %s", op->kind, op->key);
    if (op->macro) sb_printf(&sb, " macro=%s", op->macro);
    if (op->level.set) sb_printf(&sb, " level=%lld", (long long)op->level.v);
    if (op->entry.set) sb_printf(&sb, " entry=%lld", (long long)op->entry.v);
    if (op->has_value) {
        if (op->value.is_float) {
            char *r = pyfloat_repr(op->value.f);
            sb_printf(&sb, " value=%s", r);
            free(r);
        } else {
            sb_printf(&sb, " value=%lld", (long long)op->value.i);
        }
    }
    if ((!strcmp(op->kind, "assist") || !strcmp(op->kind, "unison")) && !op->twin) sb_puts(&sb, " twin=False");
    if (op->has_rules) sb_printf(&sb, " %zu rule(s)", op->n_rules);
    return sb_take(&sb);
}

static int64_t int_value(const SrcOp *op)
{
    if (op->value.is_float) util_die("src_stage: a %s op takes an int value", op->kind);
    return op->value.i;
}

bool src_stage_run_op(const char *root, int64_t char_id, const SrcOp *op, StrList *written, SrcPatchErr *err)
{
    const char *k = op->kind;
    SrcPatchSlot slot = SRC_PATCH_SLOT_NAME(op->key);
    clear_err(err);
    if (!strcmp(k, "restore-file")) {
        /* Internal undo rebase operation. Its before-image hash prevents
         * overwriting edits made outside the editor since the last Save. */
        StrList paths = src_stage_stage_files(char_id);
        bool allowed = false;
        for (size_t i = 0; i < paths.n; i++)
            if (!strcmp(paths.v[i], op->key)) allowed = true;
        strlist_free(&paths);
        strlist_free(written);
        if (!allowed || !op->macro || strlen(op->macro) < 65 || op->macro[64] != '\n')
            return src_patch_fail(err, "Invalid source undo image");
        char *path = backup_git_path_join(root, op->key);
        size_t n = 0;
        unsigned char *old = util_read_bytes(path, &n);
        char hash[65] = {0};
        if (old) sha256_hex_of(old, n, hash);
        const char *desired = op->macro + 65;
        size_t desired_n = strlen(desired);
        bool equal = old && n == desired_n && !memcmp(old, desired, n);
        bool matches = old && !strncmp(hash, op->macro, 64);
        free(old);
        if (!matches) {
            bool ok = src_patch_fail(err, "Source changed since the saved baseline: %s", path);
            free(path);
            return ok;
        }
        if (!equal) {
            if (!util_write_bytes(path, desired, desired_n)) {
                bool ok = fail_os(err, "write", path);
                free(path);
                return ok;
            }
            strlist_push(written, path);
        }
        free(path);
        return true;
    }
    if (!strcmp(k, "assist"))
        return src_patch_set_assist(root, char_id, slot, op->macro, op->level, op->twin, written, err);
    if (!strcmp(k, "unison"))
        return src_patch_set_unison(root, char_id, slot, op->macro, op->level, op->entry, op->twin, written, err);
    if (!strcmp(k, "counter")) return src_patch_set_counter(root, char_id, slot, op->macro, op->level, written, err);
    if (!strcmp(k, "offset") && op->has_value)
        return src_patch_set_entry_offset(root, char_id, slot, int_value(op), written, err);
    if (!strcmp(k, "type") && op->has_value)
        return src_patch_set_assist_type(root, char_id, slot, int_value(op), written, err);
    if (!strcmp(k, "timer") && op->has_value) {
        FdTimers t = {0};
        FdTimerDuration *td = NULL;
        bool ok;
        int64_t frames = int_value(op);
        frame_data_editor_timer_durations(root, char_id, &t); /* the installs and the editor's own countdowns */
        for (size_t i = 0; i < t.n && !td; i++)
            if (!strcmp(t.v[i].macro, op->key)) td = &t.v[i];
        if (!td) {
            frame_data_timers_free(&t);
            strlist_free(written);
            return src_patch_fail(err, "%s has no timer in the source any more; read the timers again", op->key);
        }
        ok = src_patch_set_timer_frames(root, td, frames, written, err);
        frame_data_timers_free(&t);
        return ok;
    }
    if (!strcmp(k, "prop") && op->has_value)
        return char_props_apply_change(root, char_id, op->key, op->value, written, err);
    if (!strcmp(k, "nml") && op->has_rules)
        return nml_cancels_apply_change(root, char_id, op->rules, op->n_rules, written, err);
    {
        char *d = src_stage_op_describe(op);
        strlist_free(written);
        src_patch_fail(err, "cannot apply %s: not a known change", d);
        free(d);
        return false;
    }
}

static void push_unique(StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return;
    strlist_push(l, s);
}

StrList src_stage_stage_files(int64_t char_id)
{
    StrList rel = {0}, timers = {0}, cpf = char_props_files_for(char_id), nml = nml_cancels_files_for();
    char buf[64];
    snprintf(buf, sizeof buf, "src/s_pl%02llx.c", (long long)char_id);
    push_unique(&rel, buf);
    push_unique(&rel, "src/chrdef.c");
    push_unique(&rel, "src/sel_light.c");
    push_unique(&rel, "src/sel_label.c");
    snprintf(buf, sizeof buf, "include/pl%02llx_def.h", (long long)char_id);
    push_unique(&rel, buf);
    frame_data_timer_source_files(char_id, &timers);
    for (size_t i = 0; i < timers.n; i++) {
        StrBuf sb;
        char *s;
        sb_init(&sb);
        sb_printf(&sb, "src/%s", timers.v[i]);
        s = sb_take(&sb);
        push_unique(&rel, s);
        free(s);
    }
    for (size_t i = 0; i < cpf.n; i++) push_unique(&rel, cpf.v[i]);
    for (size_t i = 0; i < nml.n; i++) push_unique(&rel, nml.v[i]);
    strlist_free(&timers);
    strlist_free(&cpf);
    strlist_free(&nml);
    return rel;
}

/* ---- the mirror folders ---- */

static char *temp_dir;
static StrList mirrors; /* _MIRRORS: mirror folders still on disk */
static bool atexit_set;

void src_stage_set_temp_dir(const char *dir)
{
    free(temp_dir);
    temp_dir = dir ? util_xstrdup(dir) : NULL;
}

static void rm_tree(const char *dir)
{
    char pat[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char sub[MAX_PATH * 2];
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            snprintf(sub, sizeof sub, "%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                rm_tree(sub);
            } else {
                SetFileAttributesA(sub, FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(sub);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}

static void forget_mirror(const char *m)
{
    for (size_t i = 0; i < mirrors.n; i++)
        if (!strcmp(mirrors.v[i], m)) {
            free(mirrors.v[i]);
            memmove(&mirrors.v[i], &mirrors.v[i + 1], (mirrors.n - i - 1) * sizeof mirrors.v[0]);
            mirrors.n--;
            return;
        }
}

/* _remove_mirrors */
static void remove_mirrors(void)
{
    for (size_t i = 0; i < mirrors.n; i++) rm_tree(mirrors.v[i]);
    strlist_free(&mirrors);
}

/* tempfile.mkdtemp(prefix=prefix): a new folder, NULL when none could be made */
static char *make_temp(const char *prefix)
{
    static const char chars[] = "abcdefghijklmnopqrstuvwxyz0123456789_";
    static unsigned long long seed;
    char base[MAX_PATH + 1];
    const char *dir = temp_dir;
    if (!dir) {
        DWORD n = GetTempPathA(sizeof base, base);
        if (n == 0 || n > sizeof base) return NULL;
        if (n > 3 && (base[n - 1] == '\\' || base[n - 1] == '/')) base[n - 1] = 0;
        dir = base;
    }
    if (!seed) seed = (unsigned long long)GetTickCount64() * 6364136223846793005ULL ^ GetCurrentProcessId();
    for (int tries = 0; tries < 10000; tries++) {
        char name[64], *path;
        size_t p = (size_t)snprintf(name, sizeof name, "%s", prefix);
        for (int i = 0; i < 8; i++) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            name[p++] = chars[(seed >> 33) % (sizeof chars - 1)];
        }
        name[p] = 0;
        path = backup_git_path_join(dir, name);
        if (CreateDirectoryA(path, NULL)) return path;
        free(path);
        if (GetLastError() != ERROR_ALREADY_EXISTS) return NULL;
    }
    return NULL;
}

static char *parent_of(const char *path)
{
    char *d = util_xstrdup(path), *s = strrchr(d, '\\');
    if (s) *s = 0;
    return d;
}

/* _copy_files. The mirror also gets every character's include/plXX_def.h (0x00..0x3a) that is not in the list: the C
 * move names of frame_data read them under the root they are given, where the Python reads the real tree's. */
static bool copy_files(SrcStage *st, SrcPatchErr *err)
{
    StrList rel = src_stage_stage_files(st->char_id);
    bool ok = true;
    for (int ch = 0; ch < 0x3B; ch++) {
        char hdr[32];
        snprintf(hdr, sizeof hdr, "include/pl%02x_def.h", ch);
        push_unique(&rel, hdr);
    }
    for (size_t i = 0; i < rel.n && ok; i++) {
        char *src = backup_git_path_join(st->repo_root, rel.v[i]), *dst = backup_git_path_join(st->mirror, rel.v[i]);
        if (util_file_exists(src)) {
            size_t n = 0;
            unsigned char *b = util_read_bytes(src, &n);
            char *dir = parent_of(dst);
            if (!b) ok = fail_os(err, "copy", src);
            else if (!util_mkdirs(dir) || !util_write_bytes(dst, b, n)) ok = fail_os(err, "copy", src);
            free(dir);
            free(b);
        }
        free(src);
        free(dst);
    }
    strlist_free(&rel);
    frame_data_clear_source_caches();
    return ok;
}

bool src_stage_open(SrcStage *st, const char *repo_root, int64_t char_id, SrcPatchErr *err)
{
    char prefix[32];
    memset(st, 0, sizeof *st);
    clear_err(err);
    st->repo_root = util_xstrdup(repo_root);
    st->char_id = char_id;
    snprintf(prefix, sizeof prefix, "mvc2_src_pl%02llx_", (long long)char_id);
    st->mirror = make_temp(prefix);
    if (!st->mirror) {
        fail_os(err, "create", temp_dir ? temp_dir : "a folder in the temporary folder");
        free(st->repo_root);
        st->repo_root = NULL;
        return false;
    }
    if (!atexit_set) {
        atexit(remove_mirrors);
        atexit_set = true;
    }
    strlist_push(&mirrors, st->mirror);
    if (!copy_files(st, err)) {
        src_stage_close(st);
        return false;
    }
    return true;
}

/* ---- staged ops ---- */

static SrcStageOp op_copy(const SrcOp *op)
{
    SrcStageOp o;
    o.kind = util_xstrdup(op->kind);
    o.key = util_xstrdup(op->key);
    o.macro = op->macro ? util_xstrdup(op->macro) : NULL;
    o.rules = NULL;
    if (op->has_rules && op->n_rules) {
        o.rules = calloc(op->n_rules, sizeof *o.rules);
        if (!o.rules) util_die("out of memory");
        for (size_t i = 0; i < op->n_rules; i++) {
            o.rules[i] = op->rules[i];
            o.rules[i].comment = op->rules[i].comment ? util_xstrdup(op->rules[i].comment) : NULL;
        }
    }
    o.op = *op;
    o.op.kind = o.kind;
    o.op.key = o.key;
    o.op.macro = o.macro;
    o.op.rules = o.rules;
    return o;
}

static void op_free(SrcStageOp *o)
{
    if (o->rules)
        for (size_t i = 0; i < o->op.n_rules; i++) free(o->rules[i].comment);
    free(o->rules);
    free(o->kind);
    free(o->key);
    free(o->macro);
}

void src_stage_ops_free(SrcStageOpVec *ops)
{
    for (size_t i = 0; i < ops->n; i++) op_free(&ops->v[i]);
    VEC_FREE(ops);
}

SrcStageOpVec src_stage_ops_copy(const SrcStageOp *ops, size_t n)
{
    SrcStageOpVec out = {0};
    if (!n) return out;
    out.v = util_xcalloc(n, sizeof *out.v);
    out.n = out.cap = n;
    for (size_t i = 0; i < n; i++) out.v[i] = op_copy(&ops[i].op);
    return out;
}

static bool opt_str_eq(const char *a, const char *b)
{
    if (a == b) return true;
    if (!a || !b) return false;
    return !strcmp(a, b);
}

static bool op_equal(const SrcOp *a, const SrcOp *b)
{
    if (!opt_str_eq(a->kind, b->kind) || !opt_str_eq(a->key, b->key) || !opt_str_eq(a->macro, b->macro)) return false;
    if (a->level.set != b->level.set || (a->level.set && a->level.v != b->level.v)) return false;
    if (a->entry.set != b->entry.set || (a->entry.set && a->entry.v != b->entry.v)) return false;
    if (a->has_value != b->has_value) return false;
    if (a->has_value) {
        if (a->value.is_float != b->value.is_float) return false;
        if (a->value.is_float ? a->value.f != b->value.f : a->value.i != b->value.i) return false;
    }
    if (a->twin != b->twin || a->has_rules != b->has_rules) return false;
    if (a->n_rules != b->n_rules) return false;
    for (size_t i = 0; i < a->n_rules; i++) {
        const NmlRule *ra = &a->rules[i], *rb = &b->rules[i];
        if (ra->src != rb->src || ra->tgt != rb->tgt || ra->dirs != rb->dirs) return false;
        if (!opt_str_eq(ra->comment, rb->comment)) return false;
    }
    return true;
}

bool src_stage_ops_equal(const SrcStageOp *a, size_t na, const SrcStageOp *b, size_t nb)
{
    if (na != nb) return false;
    for (size_t i = 0; i < na; i++)
        if (!op_equal(&a[i].op, &b[i].op)) return false;
    return true;
}

void src_stage_close(SrcStage *st)
{
    if (st->mirror) {
        rm_tree(st->mirror);
        char_props_forget_root(st->mirror);
        forget_mirror(st->mirror);
        free(st->mirror);
        st->mirror = NULL;
    }
    frame_data_clear_source_caches();
    src_stage_ops_free(&st->ops);
    strlist_free(&st->touched);
    free(st->repo_root);
    st->repo_root = NULL;
}

/* Path(p).resolve().relative_to(mirror.resolve()).as_posix() */
static char *relative_to_mirror(const char *mirror, const char *p)
{
    size_t n = strlen(mirror);
    char *r;
    if (strncmp(p, mirror, n) || (p[n] != '\\' && p[n] != '/'))
        util_die("ValueError: %s is not in the subpath of %s", p, mirror);
    r = util_xstrdup(p + n + 1);
    for (char *c = r; *c; c++)
        if (*c == '\\') *c = '/';
    return r;
}

bool src_stage_apply(SrcStage *st, const SrcOp *op, StrList *written, SrcPatchErr *err)
{
    if (!src_stage_run_op(st->mirror, st->char_id, op, written, err)) return false;
    for (size_t i = 0; i < written->n; i++) {
        char *rel = relative_to_mirror(st->mirror, written->v[i]);
        push_unique(&st->touched, rel);
        free(rel);
    }
    if (written->n) {
        SrcStageOp o = op_copy(op);
        VEC_PUSH(&st->ops, o);
    }
    return true;
}

bool src_stage_reset(SrcStage *st, const SrcOp *ops, size_t n, SrcPatchErr *err)
{
    SrcStage next;
    StrList w = {0};
    clear_err(err);
    bool ok = src_stage_open(&next, st->repo_root, st->char_id, err);
    for (size_t i = 0; i < n && ok; i++) {
        strlist_free(&w);
        ok = src_stage_apply(&next, &ops[i], &w, err);
    }
    strlist_free(&w);
    if (ok) {
        src_stage_close(st);
        *st = next;
    } else if (next.repo_root) {
        src_stage_close(&next);
    }
    return ok;
}

/* ---- what the panel shows ---- */

void src_stage_assists(const SrcStage *st, FdAssists *out)
{
    frame_data_parse_assist_details(st->mirror, st->char_id, out);
}

void src_stage_timers(const SrcStage *st, FdTimers *out)
{
    frame_data_extract_timer_durations(st->mirror, st->char_id, out);
}

void src_stage_unison_entries(const SrcStage *st, FdPersonalSites *out)
{
    frame_data_unison_entries(st->mirror, st->char_id, out);
}

bool src_stage_properties(const SrcStage *st, CharProps *out, SrcPatchErr *err)
{
    return char_props_read_character(st->mirror, st->char_id, out, err);
}

void src_stage_type_names(const SrcStage *st, StrList *out)
{
    frame_data_assist_type_names(st->mirror, out);
}

/* ---- Save ---- */

static int str_cmp(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

StrList src_stage_backup_files(const SrcStage *st)
{
    StrList sorted = {0}, out = {0};
    for (size_t i = 0; i < st->touched.n; i++) strlist_push(&sorted, st->touched.v[i]);
    if (sorted.n > 1) qsort(sorted.v, sorted.n, sizeof sorted.v[0], str_cmp);
    for (size_t i = 0; i < sorted.n; i++) {
        char *p = backup_git_path_join(st->repo_root, sorted.v[i]);
        strlist_push(&out, p);
        free(p);
    }
    strlist_free(&sorted);
    return out;
}

bool src_stage_preflight(const SrcStage *st, SrcPatchErr *err)
{
    SrcStage check;
    StrList w = {0};
    bool ok = src_stage_open(&check, st->repo_root, st->char_id, err);
    for (size_t i = 0; i < st->ops.n && ok; i++)
        ok = src_stage_run_op(check.mirror, st->char_id, &st->ops.v[i].op, &w, err);
    if (check.repo_root) src_stage_close(&check);
    strlist_free(&w);
    return ok;
}

bool src_stage_commit(const SrcStage *st, StrList *written, SrcPatchErr *err)
{
    StrList w = {0};
    bool ok = true;
    strlist_free(written);
    clear_err(err);
    for (size_t i = 0; i < st->ops.n && ok; i++) {
        ok = src_stage_run_op(st->repo_root, st->char_id, &st->ops.v[i].op, &w, err);
        for (size_t k = 0; ok && k < w.n; k++) push_unique(written, w.v[k]);
    }
    strlist_free(&w);
    return ok;
}
