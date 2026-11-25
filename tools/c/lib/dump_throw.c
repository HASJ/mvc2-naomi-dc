/* dump_throw: the sweep that checks throw_states.c against throw_states.py, and the printers of its results that the replay of
 * the recorded calls shares. `reader_dump --section throw` runs the sweep.
 *
 * The replay of the real calls is not in the library. It is the scratch program handoff/throw_replay.c (untracked, built against
 * libmvc2tools.a), which reads the log that the scratch script handoff/py/throw_record.py writes and prints through the
 * functions declared in dump_throw.h, so that the replay and the sweep write one format.
 *
 * The result lines, in the order of the calls:
 *   specs N                          an extract_throw_specs result, then for each ThrowSpec
 *   spec no=N inputs=[(stance button) ...] command="s" states=[(g n) ...] atck=[n ...] why=["s" ...] partial=T|F
 *        setters=["f" ...] hands_to=["s" ...]
 *   view no=N stances=[s ...] ground=[b ...] crouch=[b ...] air=[b ...]     ThrowSpec.stances and buttons(stance)
 *   chain "func" case=N group=N [n ...]     an extract_chain_states result
 *
 * The sweep (throw/sweep/<stem>.txt, one file for every src/s_plXX.c): `functions N walked M`, then the result of one
 * extract_throw_specs call whose command_funcs hold every walked function, each paired with the notation "X", then
 * `chains groups=[...] calls=N nonempty=M` and one `chain` line for each of the calls that gave a non-empty list. The calls are
 * extract_chain_states(f, case, group) for every walked function f, every case from 0 to 7 and each group of SWEEP_GROUPS.
 * MVC2_DUMP_SAMPLE=K walks every K-th function of a file (default 1). The sweep reads only the repo's sources. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dump_throw.h"
#include "dump_walk.h"
#include "move_catalog_src.h"

/* The chain groups of the sweep: Char_Catch (15) and the eight groups that the recorded real calls use (the normals' groups). */
static const int64_t SWEEP_GROUPS[] = {7, 8, 9, 10, 11, 12, 15, 20, 21};

static void put_ints(StrBuf *sb, const int64_t *v, size_t n)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < n; i++) sb_printf(sb, "%s%lld", i ? " " : "", (long long)v[i]);
    sb_putc(sb, ']');
}

void dump_throw_put_specs(StrBuf *sb, const ThrowSpecVec *specs)
{
    sb_printf(sb, "specs %zu\n", specs->n);
    for (size_t i = 0; i < specs->n; i++) {
        const ThrowSpec *s = &specs->v[i];
        const char *stances[3], *btns[2];
        size_t ns;
        sb_printf(sb, "spec no=%lld inputs=[", (long long)s->catch_no);
        for (size_t k = 0; k < s->inputs.n; k++) sb_printf(sb, "%s(%s %s)", k ? " " : "", s->inputs.v[k].stance, s->inputs.v[k].button);
        sb_puts(sb, "] command=");
        dump_walk_put_q(sb, s->command);
        sb_puts(sb, " states=[");
        for (size_t k = 0; k < s->states.n; k++) sb_printf(sb, "%s(%lld %lld)", k ? " " : "", (long long)s->states.v[k].group, (long long)s->states.v[k].anim);
        sb_puts(sb, "] atck=");
        put_ints(sb, s->atck_nos.v, s->atck_nos.n);
        sb_puts(sb, " why=");
        dump_walk_put_names(sb, &s->why);
        sb_printf(sb, " partial=%c setters=", s->partial ? 'T' : 'F');
        dump_walk_put_names(sb, &s->setters);
        sb_puts(sb, " hands_to=");
        dump_walk_put_names(sb, &s->hands_to);
        sb_putc(sb, '\n');
        ns = throw_states_stances(s, stances);
        sb_printf(sb, "view no=%lld stances=[", (long long)s->catch_no);
        for (size_t k = 0; k < ns; k++) sb_printf(sb, "%s%s", k ? " " : "", stances[k]);
        sb_putc(sb, ']');
        for (int st = 0; st < 3; st++) {
            static const char *const kinds[3] = {"ground", "crouch", "air"};
            size_t nb = throw_states_buttons(s, kinds[st], btns);
            sb_printf(sb, " %s=[", kinds[st]);
            for (size_t k = 0; k < nb; k++) sb_printf(sb, "%s%s", k ? " " : "", btns[k]);
            sb_putc(sb, ']');
        }
        sb_putc(sb, '\n');
    }
}

void dump_throw_put_chain(StrBuf *sb, const char *func, int64_t case_no, int64_t group, const ThrowAnimVec *res)
{
    sb_puts(sb, "chain ");
    dump_walk_put_q(sb, func);
    sb_printf(sb, " case=%lld group=%lld ", (long long)case_no, (long long)group);
    put_ints(sb, res->v, res->n);
    sb_putc(sb, '\n');
}

/* The character of `s_plXX.c`, or -1 for another file name. */
static int char_of_file(const char *fname)
{
    int v = 0;
    if (strlen(fname) != 8 || strncmp(fname, "s_pl", 4) || strcmp(fname + 6, ".c")) return -1;
    for (int i = 4; i < 6; i++) {
        char c = fname[i];
        if (c >= '0' && c <= '9') v = v * 16 + (c - '0');
        else if (c >= 'a' && c <= 'f') v = v * 16 + (c - 'a' + 10);
        else return -1;
    }
    return v;
}

static void sweep_file(const char *root, const char *src_dir, const char *out_dir, const char *fname, int cid, int64_t k)
{
    char *path = util_path_join(src_dir, fname);
    McSrc *src = move_catalog_src_load(path);
    McDefs *defs = move_catalog_src_parse_defs(root, cid);
    StrBuf out, chains;
    size_t nfun = smap_len(&src->funcs), nchosen = 0, calls = 0, nonempty = 0, it = 0;
    const char *key;
    SmapVal val;
    ThrowCommand *cmds = util_xcalloc(nfun ? nfun : 1, sizeof *cmds);
    ThrowSpecVec specs;
    char leaf[512], *outpath;
    sb_init(&out);
    sb_init(&chains);
    for (size_t idx = 0; smap_next(&src->funcs, &it, &key, &val); idx++) {
        if ((int64_t)idx % k == 0) {
            cmds[nchosen].command = "X";
            cmds[nchosen].func = ((const CFunc *)val.p)->name;
            nchosen++;
        }
    }
    snprintf(leaf, sizeof leaf, "# throw/sweep/%.*s.txt\nfile %s\n", (int)strlen(fname) - 2, fname, fname);
    sb_puts(&out, leaf);
    sb_printf(&out, "functions %zu walked %zu\n", nfun, nchosen);
    specs = throw_states_extract_throw_specs(&src->funcs, &defs->values, cid, cmds, nchosen, src->stripped);
    dump_throw_put_specs(&out, &specs);
    throw_states_specs_free(&specs);
    for (size_t i = 0; i < nchosen; i++) {
        for (int64_t c = 0; c < 8; c++) {
            for (size_t g = 0; g < sizeof SWEEP_GROUPS / sizeof SWEEP_GROUPS[0]; g++) {
                ThrowAnimVec res = throw_states_extract_chain_states(&src->funcs, &defs->values, cmds[i].func, c, SWEEP_GROUPS[g], src->stripped);
                calls++;
                if (res.n) {
                    nonempty++;
                    dump_throw_put_chain(&chains, cmds[i].func, c, SWEEP_GROUPS[g], &res);
                }
                VEC_FREE(&res);
            }
        }
    }
    sb_puts(&out, "chains groups=");
    put_ints(&out, SWEEP_GROUPS, sizeof SWEEP_GROUPS / sizeof SWEEP_GROUPS[0]);
    sb_printf(&out, " calls=%zu nonempty=%zu\n", calls, nonempty);
    sb_puts(&out, chains.s);
    snprintf(leaf, sizeof leaf, "%.*s.txt", (int)strlen(fname) - 2, fname);
    outpath = util_path_join(out_dir, leaf);
    if (!util_write_bytes(outpath, out.s, out.len)) util_die("cannot write %s", outpath);
    free(outpath);
    free(cmds);
    sb_free(&out);
    sb_free(&chains);
    move_catalog_src_defs_free(defs);
    move_catalog_src_free(src);
    free(path);
}

int dump_throw(const DumpOpts *opts)
{
    const char *env = getenv("MVC2_DUMP_SAMPLE");
    int64_t k = 1;
    char *src_dir = util_path_join(opts->root, "src");
    char *out_dir = util_path_join(opts->out_dir, "throw/sweep");
    StrList files;
    if (env && !util_py_int(env, 10, &k)) util_die("MVC2_DUMP_SAMPLE is not an integer: %s", env);
    if (k < 1) util_die("MVC2_DUMP_SAMPLE must be at least 1");
    if (!util_mkdirs(out_dir)) util_die("cannot create %s", out_dir);
    files = util_list_dir(src_dir, "s_pl*.c");
    for (size_t i = 0; i < files.n; i++) {
        int cid = char_of_file(files.v[i]);
        if (cid >= 0) sweep_file(opts->root, src_dir, out_dir, files.v[i], cid, k);
    }
    strlist_free(&files);
    free(src_dir);
    free(out_dir);
    return 0;
}
