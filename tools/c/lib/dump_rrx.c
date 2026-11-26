/* dump_rrx: sweep dumper (matching handoff/py/rrx_dump.py) and --stage fx call-log replayer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "calc_core.h"
#include "code_timing.h"
#include "dump_rr.h"
#include "dump_rrx.h"
#include "frame_data.h"
#include "move_catalog.h"
#include "pyjson.h"
#include "routine_run.h"
#include "routine_run_effects.h"
#include "util.h"

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static int cmp_i64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return x < y ? -1 : x > y;
}

static bool ends_with_c(const char *s)
{
    size_t n = strlen(s);
    return n >= 2 && s[n - 2] == '.' && (s[n - 1] == 'c' || s[n - 1] == 'C');
}

static void write_out(const char *dir, const char *name, const StrBuf *sb)
{
    char *path = util_path_join(dir, name);
    if (!util_write_bytes(path, sb->s ? sb->s : "", sb->len)) util_die("cannot write %s", path);
    free(path);
}

static void put_sorted_set(StrBuf *sb, const CalcSet *set)
{
    size_t it = 0, n = 0;
    CalcSym k;
    const char **v = util_xmalloc((calc_set_len(set) + 1) * sizeof *v);
    while (calc_set_next(set, &it, &k)) v[n++] = k;
    qsort(v, n, sizeof *v, cmp_str);
    for (size_t i = 0; i < n; i++) {
        if (i) sb_putc(sb, ' ');
        sb_puts(sb, v[i]);
    }
    free(v);
}

int dump_rrx_sweep(const char *root, const char *out, int lo, int hi)
{
    const StrMap *offs, *hw;
    StrBuf sb;
    size_t it;
    const char *k;
    SmapVal v;
    char *srcdir;
    size_t nfiles = 0, nconsts = 0;
    clock_t t0 = clock();

    if (!util_mkdirs(out)) util_die("cannot create %s", out);
    sb_init(&sb);

    offs = routine_run_effects_offsets();
    hw = routine_run_effects_hit_work_defines();
    sb_printf(&sb, "offsets %zu\n", smap_len(offs));
    it = 0;
    while (smap_next(offs, &it, &k, &v)) sb_printf(&sb, "  %s %lld\n", k, (long long)v.i);
    sb_printf(&sb, "hit_work_defines %zu\n", smap_len(hw));
    it = 0;
    while (smap_next(hw, &it, &k, &v)) sb_printf(&sb, "  %s %lld\n", k, (long long)v.i);
    write_out(out, "global.txt", &sb);

    srcdir = util_path_join(root, "src");
    for (int cid = lo; cid <= hi; cid++) {
        char chex[8], pat1[32], pat2[32], fname[32];
        const StrMap *writers;
        StrList l1, l2, stems = {0};
        const char **wkeys;
        size_t nw = 0;

        snprintf(chex, sizeof chex, "%02x", cid);
        sb_clear(&sb);
        sb_printf(&sb, "char %s\n", chex);

        writers = routine_run_effects_lw_writers(cid);
        sb_printf(&sb, "lw_writers %zu\n", smap_len(writers));
        wkeys = util_xmalloc((smap_len(writers) + 1) * sizeof *wkeys);
        it = 0;
        while (smap_next(writers, &it, &k, &v)) wkeys[nw++] = k;
        qsort(wkeys, nw, sizeof *wkeys, cmp_str);
        for (size_t i = 0; i < nw; i++) {
            smap_get(writers, wkeys[i], &v);
            sb_printf(&sb, "  %s ", wkeys[i]);
            put_sorted_set(&sb, v.p);
            sb_putc(&sb, '\n');
        }
        free(wkeys);

        snprintf(pat1, sizeof pat1, "shl%s_*.c", chex);
        snprintf(pat2, sizeof pat2, "pls%s_*.c", chex);
        l1 = util_list_dir(srcdir, pat1);
        l2 = util_list_dir(srcdir, pat2);
        for (size_t i = 0; i < l1.n; i++)
            if (ends_with_c(l1.v[i])) strlist_push_n(&stems, l1.v[i], strlen(l1.v[i]) - 2);
        for (size_t i = 0; i < l2.n; i++)
            if (ends_with_c(l2.v[i])) strlist_push_n(&stems, l2.v[i], strlen(l2.v[i]) - 2);
        strlist_free(&l1);
        strlist_free(&l2);
        if (stems.n > 1) qsort(stems.v, stems.n, sizeof *stems.v, cmp_str);

        sb_printf(&sb, "files %zu\n", stems.n);
        for (size_t si = 0; si < stems.n; si++) {
            const char *stem = stems.v[si];
            const RrxFile *f = routine_run_effects_file(stem);
            CalcSet *members;
            const char **mkeys;
            size_t nm = 0;
            CalcSym msym;
            if (!f) {
                sb_printf(&sb, "file %s missing\n", stem);
                continue;
            }
            nfiles++;
            sb_printf(&sb, "file %s attacks=%d anchored=%d ltypes=%zu defines=%zu lw_macros=%zu\n", stem,
                      f->attacks ? 1 : 0, f->anchored ? 1 : 0, smap_len(&f->ltypes), smap_len(&f->defines),
                      calc_set_len(f->lw_macros));
            it = 0;
            while (smap_next(&f->ltypes, &it, &k, &v)) {
                sb_printf(&sb, "  ltype %s %d %c\n", k, routine_run_width_bits(v.i),
                          routine_run_width_signed(v.i) ? 's' : 'u');
            }
            if (calc_set_len(f->lw_macros) > 0) {
                sb_puts(&sb, "  lw_macros ");
                put_sorted_set(&sb, f->lw_macros);
                sb_putc(&sb, '\n');
            }

            members = calc_set_new();
            calc_set_add(members, calc_sym("routine_1"));
            calc_set_add(members, calc_sym("ready_flag"));
            it = 0;
            while (smap_next(&f->ltypes, &it, &k, &v)) calc_set_add(members, calc_sym(k));
            it = 0;
            while (smap_next(writers, &it, &k, &v)) {
                if (calc_set_has(v.p, calc_sym(stem))) calc_set_add(members, calc_sym(k));
            }
            mkeys = util_xmalloc((calc_set_len(members) + 1) * sizeof *mkeys);
            it = 0;
            while (calc_set_next(members, &it, &msym)) mkeys[nm++] = msym;
            qsort(mkeys, nm, sizeof *mkeys, cmp_str);
            for (size_t mi = 0; mi < nm; mi++) {
                const IntVec *cw = routine_run_effects_const_writes(stem, mkeys[mi]);
                nconsts++;
                if (!cw) {
                    sb_printf(&sb, "  const %s none\n", mkeys[mi]);
                } else {
                    int64_t *tmp = cw->n ? util_xmalloc(cw->n * sizeof *tmp) : NULL;
                    if (tmp) {
                        memcpy(tmp, cw->v, cw->n * sizeof *tmp);
                        qsort(tmp, cw->n, sizeof *tmp, cmp_i64);
                    }
                    sb_printf(&sb, "  const %s [", mkeys[mi]);
                    for (size_t ci = 0; ci < cw->n; ci++) {
                        if (ci) sb_putc(&sb, ' ');
                        sb_printf(&sb, "%lld", (long long)tmp[ci]);
                    }
                    sb_puts(&sb, "]\n");
                    free(tmp);
                }
            }
            free(mkeys);
            calc_set_free(members);
        }
        strlist_free(&stems);
        snprintf(fname, sizeof fname, "char%s.txt", chex);
        write_out(out, fname, &sb);
    }

    printf("sweep chars=%d files=%zu consts=%zu time=%.2fs\n", hi - lo + 1, nfiles, nconsts,
           (double)(clock() - t0) / CLOCKS_PER_SEC);
    free(srcdir);
    sb_free(&sb);
    return 0;
}

/* ---- replay (supports --stage fx: core + routine_run_effects_install, no float stage) ---- */

typedef struct {
    const McSrc *mc;
    const RrShotSrc *shot;
} ReplaySrc;

typedef struct {
    StrMap map;
    bool is_str;
} ReplayMap;

typedef struct {
    bool ok;
    RrRoutineRun run;
} ReplayRun;

static const StrMap *resolve_src(const ReplaySrc *srcs, size_t nsrcs, const PyJson *ref)
{
    const PyJson *id_j, *part_j;
    size_t id;
    const char *part;
    if (!ref || pyjson_type(ref) == PYJSON_NULL) return NULL;
    id_j = pyjson_obj_get(ref, "src");
    id = (size_t)pyjson_get_int(id_j);
    if (id < 1 || id > nsrcs) util_die("replay: bad src id %zu", id);
    part_j = pyjson_obj_get(ref, "part");
    part = part_j ? pyjson_get_str(part_j) : "funcs";
    if (srcs[id - 1].mc) {
        if (!strcmp(part, "funcs")) return &srcs[id - 1].mc->funcs;
        if (!strcmp(part, "tables")) return &srcs[id - 1].mc->tables;
        if (!strcmp(part, "int_tables")) return &srcs[id - 1].mc->int_tables;
        util_die("replay: unknown src part %s", part);
    }
    if (srcs[id - 1].shot && !strcmp(part, "funcs")) return &srcs[id - 1].shot->funcs;
    util_die("replay: bad src ref %zu/%s", id, part);
}

static const StrMap *resolve_map(const ReplayMap *maps, size_t nmaps, const PyJson *ref)
{
    size_t id;
    if (!ref || pyjson_type(ref) == PYJSON_NULL) return NULL;
    id = (size_t)pyjson_get_int(pyjson_obj_get(ref, "map"));
    if (id < 1 || id > nmaps) util_die("replay: bad map id %zu", id);
    return &maps[id - 1].map;
}

static const FdPlDatCharData *resolve_data(const FdPlDatCharData *const *datas, size_t ndatas, const PyJson *ref)
{
    size_t id;
    if (!ref || pyjson_type(ref) == PYJSON_NULL) return NULL;
    id = (size_t)pyjson_get_int(pyjson_obj_get(ref, "data"));
    if (id < 1 || id > ndatas) util_die("replay: bad data id %zu", id);
    return datas[id - 1];
}

static void apply_timing_patch(PyJson *obj, const RrTimingPatch *p)
{
    pyjson_obj_set(obj, "startup", pyjson_new_int(p->startup));
    pyjson_obj_set(obj, "active", pyjson_new_int(p->active));
    pyjson_obj_set(obj, "active_hits", pyjson_new_int(p->active_hits));
    pyjson_obj_set(obj, "active_gaps", pyjson_new_int(p->active_gaps));
    pyjson_obj_set(obj, "recovery", pyjson_new_int(p->recovery));
    pyjson_obj_set(obj, "total", pyjson_new_int(p->total));
    pyjson_obj_set(obj, "last_active_end", pyjson_new_int(p->last_active_end));
    pyjson_obj_set(obj, "hit_tick", pyjson_new_int(p->hit_tick));
    pyjson_obj_set(obj, "run_count", pyjson_new_int(p->run_count));
    pyjson_obj_set(obj, "hold_before_active", pyjson_new_bool(false));
    pyjson_obj_set(obj, "hold_after_active", pyjson_new_bool(false));
    pyjson_obj_set(obj, "has_hold", pyjson_new_bool(false));
    if (!p->shot) pyjson_obj_set(obj, "projectile", pyjson_new_bool(false));
}

int dump_rrx_replay(const char *root, const char *stage, const char *log_dir, const char *out_dir, int lo, int hi)
{
    RrHooks hooks;
    StrMap loaded_srcs;
    FdPlDatCharData *loaded_datas[256] = {0};
    StrBuf sb;
    size_t total_calls = 0;
    clock_t t0 = clock();

    if (strcmp(stage, "fx") != 0) {
        return dump_rr_replay(root, stage, log_dir, out_dir, lo, hi);
    }

    if (!util_mkdirs(out_dir)) util_die("cannot create %s", out_dir);
    routine_run_hooks_init(&hooks, RR_STAGE_CORE);
    routine_run_effects_install(&hooks);
    routine_run_set_hooks(&hooks);
    smap_init(&loaded_srcs);
    sb_init(&sb);

    for (int cid = lo; cid <= hi; cid++) {
        char lname[32], oname[32];
        char *lpath, *opath, *text, *line, *next;
        VEC(ReplaySrc) srcs = {0};
        VEC(ReplayMap) maps = {0};
        VEC(const FdPlDatCharData *) datas = {0};
        VEC(ReplayRun) runs = {0};

        snprintf(lname, sizeof lname, "log_%02x.txt", cid);
        lpath = util_path_join(log_dir, lname);
        text = util_read_text(lpath);
        if (!text) util_die("replay: cannot read %s", lpath);
        free(lpath);
        sb_clear(&sb);

        for (line = text; *line; line = next) {
            char *err = NULL;
            PyJson *o;
            const char *t;
            next = strchr(line, '\n');
            if (next) *next++ = 0;
            else next = line + strlen(line);
            if (!*line) continue;
            o = pyjson_loads(line, strlen(line), &err);
            if (!o) util_die("replay: bad json in %s: %s", lname, err ? err : "?");
            t = pyjson_get_str(pyjson_obj_get(o, "t"));
            if (!strcmp(t, "char")) {
                /* header */
            } else if (!strcmp(t, "src")) {
                size_t id = (size_t)pyjson_get_int(pyjson_obj_get(o, "id"));
                const char *via = pyjson_get_str(pyjson_obj_get(o, "via"));
                ReplaySrc rs = {0};
                if (!strcmp(via, "load_src")) {
                    const char *rel = pyjson_get_str(pyjson_obj_get(o, "path"));
                    SmapVal sv;
                    if (smap_get(&loaded_srcs, rel, &sv)) {
                        rs.mc = sv.p;
                    } else {
                        char *full = util_path_join(root, rel);
                        McSrc *mc = move_catalog_src_load(full);
                        if (!mc) util_die("replay: cannot load %s", full);
                        free(full);
                        smap_set(&loaded_srcs, rel, smap_val_p(mc));
                        rs.mc = mc;
                    }
                } else if (!strcmp(via, "shot_src")) {
                    const char *stem = pyjson_get_str(pyjson_obj_get(o, "stem"));
                    rs.shot = routine_run_shot_src(stem);
                    if (!rs.shot) util_die("replay: cannot load shot_src %s", stem);
                } else {
                    util_die("replay: unknown src via %s", via);
                }
                while (srcs.n < id) {
                    ReplaySrc z = {0};
                    VEC_PUSH(&srcs, z);
                }
                srcs.v[id - 1] = rs;
            } else if (!strcmp(t, "map")) {
                size_t id = (size_t)pyjson_get_int(pyjson_obj_get(o, "id"));
                const char *kind = pyjson_get_str(pyjson_obj_get(o, "kind"));
                const PyJson *vobj = pyjson_obj_get(o, "v");
                ReplayMap rm;
                smap_init(&rm.map);
                rm.is_str = strcmp(kind, "consts") != 0;
                for (size_t i = 0; i < pyjson_obj_len(vobj); i++) {
                    const char *k = pyjson_obj_key(vobj, i);
                    const PyJson *v = pyjson_obj_val(vobj, i);
                    if (rm.is_str) smap_set(&rm.map, k, smap_val_p(util_xstrdup(pyjson_get_str(v))));
                    else smap_set(&rm.map, k, smap_val_i(pyjson_get_int(v)));
                }
                while (maps.n < id) {
                    ReplayMap z = {0};
                    VEC_PUSH(&maps, z);
                }
                maps.v[id - 1] = rm;
            } else if (!strcmp(t, "data")) {
                size_t id = (size_t)pyjson_get_int(pyjson_obj_get(o, "id"));
                int64_t dcid = 0;
                if (!util_py_int(pyjson_get_str(pyjson_obj_get(o, "char")), 16, &dcid) || dcid < 0 || dcid > 255)
                    util_die("replay: bad data char");
                if (!loaded_datas[dcid]) {
                    char *derr = NULL;
                    loaded_datas[dcid] = util_xcalloc(1, sizeof *loaded_datas[dcid]);
                    if (frame_data_load_char_binary(root, dcid, NULL, loaded_datas[dcid], &derr) != FD_OK)
                        util_die("replay: load_char_binary %02x: %s", (unsigned)dcid, derr ? derr : "?");
                }
                while (datas.n < id) VEC_PUSH(&datas, NULL);
                datas.v[id - 1] = loaded_datas[dcid];
            } else if (!strcmp(t, "call")) {
                size_t cn = (size_t)pyjson_get_int(pyjson_obj_get(o, "n"));
                const char *f = pyjson_get_str(pyjson_obj_get(o, "f"));
                const PyJson *a = pyjson_obj_get(o, "a");
                size_t c0 = code_timing_unknown_log.n;
                sb_printf(&sb, "call %zu %s\n", cn, f);
                if (!strcmp(f, "entry_for")) {
                    const StrMap *funcs = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "funcs"));
                    const PyJson *js = pyjson_obj_get(a, "setters");
                    size_t ns = pyjson_arr_len(js);
                    const char **setters = util_xmalloc((ns + 1) * sizeof *setters);
                    for (size_t i = 0; i < ns; i++) setters[i] = pyjson_get_str(pyjson_arr_get(js, i));
                    dump_rr_opt_str(&sb, routine_run_entry_for(funcs, setters, ns));
                    free(setters);
                } else if (!strcmp(f, "reach_of")) {
                    const StrMap *funcs = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "funcs"));
                    CalcSet *r = routine_run_reach_of(funcs, pyjson_get_str(pyjson_obj_get(a, "name")));
                    dump_rr_reach(&sb, r);
                    calc_set_free(r);
                } else if (!strcmp(f, "entry_covering")) {
                    const StrMap *funcs = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "funcs"));
                    const PyJson *jg = pyjson_obj_get(a, "groups");
                    size_t ng = pyjson_arr_len(jg);
                    StrList *groups = util_xcalloc(ng + 1, sizeof *groups);
                    for (size_t i = 0; i < ng; i++) {
                        const PyJson *g = pyjson_arr_get(jg, i);
                        for (size_t j = 0; j < pyjson_arr_len(g); j++) strlist_push(&groups[i], pyjson_get_str(pyjson_arr_get(g, j)));
                    }
                    dump_rr_opt_str(&sb, routine_run_entry_covering(funcs, groups, ng));
                    for (size_t i = 0; i < ng; i++) strlist_free(&groups[i]);
                    free(groups);
                } else if (!strcmp(f, "routine_run")) {
                    const StrMap *funcs = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "funcs"));
                    const StrMap *tables = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "tables"));
                    const StrMap *consts = resolve_map(maps.v, maps.n, pyjson_obj_get(a, "consts"));
                    const FdPlDatCharData *data = resolve_data(datas.v, datas.n, pyjson_obj_get(a, "data"));
                    const char *entry = pyjson_get_str(pyjson_obj_get(a, "entry"));
                    RrRunOpts opts = routine_run_opts_default();
                    const PyJson *jv;
                    bool ok = false;
                    RrRoutineRun rr_res;
                    RrStatus st;
                    jv = pyjson_obj_get(a, "level");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_level = true;
                        opts.level = pyjson_get_int(jv);
                    }
                    jv = pyjson_obj_get(a, "limit");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) opts.limit = (int32_t)pyjson_get_int(jv);
                    jv = pyjson_obj_get(a, "freeze");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_freeze = true;
                        opts.freeze = pyjson_get_int(jv);
                    }
                    opts.int_tables = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "int_tables"));
                    jv = pyjson_obj_get(a, "airborne");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) opts.airborne = pyjson_get_bool(jv) ? 1 : 0;
                    jv = pyjson_obj_get(a, "facing");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_facing = true;
                        opts.facing = pyjson_get_int(jv);
                    }
                    jv = pyjson_obj_get(a, "main");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) opts.main = pyjson_get_str(jv);
                    jv = pyjson_obj_get(a, "sp_type");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_sp_type = true;
                        opts.sp_type = pyjson_get_int(jv);
                    }
                    jv = pyjson_obj_get(a, "presses");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) opts.presses = pyjson_get_bool(jv);
                    jv = pyjson_obj_get(a, "act_st");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_act_st = true;
                        opts.act_st = pyjson_get_int(jv);
                    }
                    opts.file_defs = resolve_map(maps.v, maps.n, pyjson_obj_get(a, "file_defs"));
                    jv = pyjson_obj_get(a, "routine_2");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_routine_2 = true;
                        opts.routine_2 = pyjson_get_int(jv);
                    }
                    jv = pyjson_obj_get(a, "guard");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_guard = true;
                        opts.guard_tick = (int32_t)pyjson_get_int(pyjson_arr_get(jv, 0));
                        opts.guard_stop = (int32_t)pyjson_get_int(pyjson_arr_get(jv, 1));
                    }
                    st = routine_run_run(funcs, tables, consts, data, entry, &opts, &ok, &rr_res);
                    if (st == RS_INTERNAL) {
                        sb_printf(&sb, "= raised %s\n", routine_run_err.cls ? routine_run_err.cls : "Exception");
                        routine_run_err_clear();
                    } else {
                        dump_rr_run(&sb, ok, &rr_res);
                        if (ok) {
                            while (runs.n < cn) {
                                ReplayRun z = {0};
                                VEC_PUSH(&runs, z);
                            }
                            runs.v[cn - 1].ok = true;
                            runs.v[cn - 1].run = rr_res;
                        }
                    }
                } else if (!strcmp(f, "timing_from_run")) {
                    size_t rid = (size_t)pyjson_get_int(pyjson_obj_get(a, "run"));
                    const FdPlDatCharData *data = resolve_data(datas.v, datas.n, pyjson_obj_get(a, "data"));
                    const PyJson *base = pyjson_obj_get(a, "base");
                    bool is_attack = pyjson_type(pyjson_obj_get(base, "startup")) != PYJSON_NULL;
                    bool projectile = pyjson_get_bool(pyjson_obj_get(base, "projectile"));
                    int64_t eff_start = pyjson_get_int(pyjson_obj_get(base, "eff_start"));
                    RrTimingPatch patch;
                    if (rid < 1 || rid > runs.n || !runs.v[rid - 1].ok) util_die("replay: bad run id %zu", rid);
                    if (routine_run_timing_from_run(&runs.v[rid - 1].run, data, is_attack, projectile, eff_start, &patch)) {
                        PyJson *patched = pyjson_copy(base);
                        char *js;
                        apply_timing_patch(patched, &patch);
                        js = pyjson_dumps(patched, -1, false, true);
                        sb_printf(&sb, "= %s\n", js);
                        free(js);
                        pyjson_free(patched);
                    } else {
                        sb_puts(&sb, "= none\n");
                    }
                } else if (!strcmp(f, "busy_from_run")) {
                    size_t rid = (size_t)pyjson_get_int(pyjson_obj_get(a, "run"));
                    int64_t freeze = pyjson_get_int(pyjson_obj_get(a, "freeze"));
                    if (rid < 1 || rid > runs.n || !runs.v[rid - 1].ok) util_die("replay: bad run id %zu", rid);
                    sb_printf(&sb, "= %lld\n", (long long)routine_run_busy_from_run(&runs.v[rid - 1].run, freeze));
                } else {
                    util_die("replay: unknown call %s", f);
                }
                dump_rr_logs(&sb, c0);
                total_calls++;
            } else {
                util_die("replay: unknown record type %s", t);
            }
            pyjson_free(o);
        }

        snprintf(oname, sizeof oname, "char%02x.txt", cid);
        opath = util_path_join(out_dir, oname);
        if (!util_write_bytes(opath, sb.s ? sb.s : "", sb.len)) util_die("cannot write %s", opath);
        free(opath);
        free(text);

        for (size_t i = 0; i < runs.n; i++)
            if (runs.v[i].ok) routine_run_result_free(&runs.v[i].run);
        VEC_FREE(&runs);
        for (size_t i = 0; i < maps.n; i++) {
            if (maps.v[i].is_str) routine_run_defines_free(&maps.v[i].map);
            else smap_free(&maps.v[i].map);
        }
        VEC_FREE(&maps);
        VEC_FREE(&srcs);
        VEC_FREE(&datas);
    }

    printf("replay stage=%s chars=%d calls=%zu time=%.2fs\n", stage, hi - lo + 1, total_calls,
           (double)(clock() - t0) / CLOCKS_PER_SEC);
    sb_free(&sb);
    routine_run_set_hooks(NULL);
    routine_run_hooks_free(&hooks);
    code_timing_reader_caches_clear();
    {
        size_t it = 0;
        const char *k;
        SmapVal v;
        while (smap_next(&loaded_srcs, &it, &k, &v)) move_catalog_src_free(v.p);
        smap_free(&loaded_srcs);
    }
    for (int i = 0; i < 256; i++) {
        if (loaded_datas[i]) {
            frame_data_free(loaded_datas[i]);
            free(loaded_datas[i]);
        }
    }
    return 0;
}
