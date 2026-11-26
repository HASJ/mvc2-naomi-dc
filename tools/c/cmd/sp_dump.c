/* sp_dump ROOT: runs a fixed list of src_patch writes on a copy of the repo at ROOT and prints each outcome, one line
 * each: what handoff/py/sp_dump.py prints for tools/move_editor/src_patch.py on another copy, so the two outputs can be
 * compared byte for byte. Each write that succeeds is undone (the file's old bytes are written back). Never give it a
 * real checkout: it writes into ROOT/src. */
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backup_git.h"
#include "frame_data.h"
#include "src_patch.h"
#include "util.h"

static const char *root;
static StrList W;
static SrcPatchErr E;

static char *join3(const char *a, const char *b, const char *c)
{
    char *p = backup_git_path_join(a, b), *q = backup_git_path_join(p, c);
    free(p);
    return q;
}

static StrList macros_of(int cid)
{
    char name[32], prefix[16], *path, *text;
    StrList lines, out = {0};
    snprintf(name, sizeof name, "pl%02x_def.h", cid);
    snprintf(prefix, sizeof prefix, "pl%02x_sp_", cid);
    path = join3(root, "include", name);
    text = util_read_text(path);
    free(path);
    if (!text) return out;
    lines = util_py_splitlines(text, false);
    for (size_t i = 0; i < lines.n; i++) {
        char *ls = util_py_lstrip(lines.v[i]);
        StrList w = util_py_split_ws(lines.v[i]);
        if (util_startswith(ls, "#define") && w.n > 1 && util_startswith(w.v[1], prefix)) strlist_push(&out, w.v[1]);
        strlist_free(&w);
        free(ls);
    }
    strlist_free(&lines);
    free(text);
    return out;
}

static const char *base(const char *p)
{
    const char *s = strrchr(p, '\\');
    return s ? s + 1 : p;
}

/* print the outcome of a write and undo it */
static void report(const char *label, const char *path, unsigned char *before, size_t blen, bool ok)
{
    if (!ok) {
        printf("%s -> ERR %s: %s\n", label, E.type, E.msg);
        src_patch_err_free(&E);
    } else {
        size_t n = 0;
        unsigned char *after = util_read_bytes(path, &n);
        printf("%s -> OK [", label);
        for (size_t i = 0; i < W.n; i++) printf("%s%s", i ? "," : "", base(W.v[i]));
        printf("] %016llx\n", (unsigned long long)util_fnv1a64(after ? after : (unsigned char *)"", after ? n : 0));
        free(after);
        if (W.n && before) {
            util_write_bytes(path, before, blen);
            frame_data_clear_source_caches();
        }
    }
    free(before);
}

static unsigned char *grab(const char *path, size_t *n)
{
    *n = 0;
    return util_read_bytes(path, n);
}

static const char *opt_s(SrcPatchOpt o, char buf[24])
{
    if (!o.set) return "None";
    snprintf(buf, 24, "%lld", (long long)o.v);
    return buf;
}

int main(int argc, char **argv)
{
    static const char *const slot_names[] = {NULL, NULL, NULL, NULL, "alpha", "beta", "gamma", "bad"};
    if (argc != 2) {
        fprintf(stderr, "usage: sp_dump ROOT\n");
        return 2;
    }
    root = argv[1];
    _setmode(_fileno(stdout), _O_BINARY); /* "\n" as the Python writes it */
    for (int cid = 0; cid < 0x3B; cid++) {
        StrList ms = macros_of(cid);
        char none[32], zzz[32], name[32], *src;
        const char *m0, *m1, *ml;
        struct {
            const char *mac;
            SrcPatchOpt lv;
        } pairs[11];
        snprintf(none, sizeof none, "pl%02x_sp_none", cid);
        snprintf(zzz, sizeof zzz, "pl%02x_sp_zzz", cid);
        m0 = ms.n ? ms.v[0] : none;
        m1 = ms.n > 1 ? ms.v[1] : m0;
        ml = ms.n ? ms.v[ms.n - 1] : m0;
        pairs[0].mac = m0, pairs[0].lv = SRC_PATCH_NONE;
        pairs[1].mac = m1, pairs[1].lv = SRC_PATCH_NONE;
        pairs[2].mac = ml, pairs[2].lv = SRC_PATCH_NONE;
        pairs[3].mac = NULL, pairs[3].lv = SRC_PATCH_INT(0);
        pairs[4].mac = NULL, pairs[4].lv = SRC_PATCH_INT(1);
        pairs[5].mac = NULL, pairs[5].lv = SRC_PATCH_INT(3);
        pairs[6].mac = m1, pairs[6].lv = SRC_PATCH_INT(2);
        pairs[7].mac = NULL, pairs[7].lv = SRC_PATCH_INT(256);
        pairs[8].mac = zzz, pairs[8].lv = SRC_PATCH_NONE;
        pairs[9].mac = "plff_x", pairs[9].lv = SRC_PATCH_NONE;
        pairs[10].mac = NULL, pairs[10].lv = SRC_PATCH_NONE;
        snprintf(name, sizeof name, "s_pl%02x.c", cid);
        src = join3(root, "src", name);
        for (int si = 0; si < 8; si++) {
            SrcPatchSlot slot = slot_names[si] ? SRC_PATCH_SLOT_NAME(slot_names[si]) : SRC_PATCH_SLOT_INDEX(si);
            char sl[16];
            if (slot_names[si]) snprintf(sl, sizeof sl, "%s", slot_names[si]);
            else snprintf(sl, sizeof sl, "%d", si);
            for (int pi = 0; pi < 11; pi++) {
                const char *mac = pairs[pi].mac;
                SrcPatchOpt lv = pairs[pi].lv;
                char lab[256], b[24];
                size_t n;
                unsigned char *before;
#define LAB(op) snprintf(lab, sizeof lab, "%02x %s %s %s %s", cid, op, sl, mac ? mac : "None", opt_s(lv, b))
                LAB("A1");
                before = grab(src, &n);
                report(lab, src, before, n, src_patch_set_assist(root, cid, slot, mac, lv, true, &W, &E));
                LAB("A0");
                before = grab(src, &n);
                report(lab, src, before, n, src_patch_set_assist(root, cid, slot, mac, lv, false, &W, &E));
                LAB("U1");
                before = grab(src, &n);
                report(lab, src, before, n,
                       src_patch_set_unison(root, cid, slot, mac, lv, SRC_PATCH_NONE, true, &W, &E));
                LAB("U0");
                before = grab(src, &n);
                report(lab, src, before, n,
                       src_patch_set_unison(root, cid, slot, mac, lv, SRC_PATCH_NONE, false, &W, &E));
                LAB("C");
                before = grab(src, &n);
                report(lab, src, before, n, src_patch_set_counter(root, cid, slot, mac, lv, &W, &E));
#undef LAB
            }
        }
        for (int entry = 2; entry <= 9; entry++) {
            if (entry > 5 && entry != 9) continue;
            for (int pi = 0; pi < 2; pi++) {
                const char *mac = pi == 0 ? m0 : NULL;
                SrcPatchOpt lv = pi == 0 ? SRC_PATCH_NONE : SRC_PATCH_INT(1);
                char lab[256], b[24];
                size_t n;
                unsigned char *before;
                snprintf(lab, sizeof lab, "%02x U1 e%d %s %s", cid, entry, mac ? mac : "None", opt_s(lv, b));
                before = grab(src, &n);
                report(lab, src, before, n,
                       src_patch_set_unison(root, cid, SRC_PATCH_SLOT_INDEX(2), mac, lv, SRC_PATCH_INT(entry), true,
                                            &W, &E));
                snprintf(lab, sizeof lab, "%02x U0 e%d %s %s", cid, entry, mac ? mac : "None", opt_s(lv, b));
                before = grab(src, &n);
                report(lab, src, before, n,
                       src_patch_set_unison(root, cid, SRC_PATCH_SLOT_INDEX(2), mac, lv, SRC_PATCH_INT(entry), false,
                                            &W, &E));
            }
        }
        {
            static const int64_t evs[] = {-100, 0, 7, 32767, 32768};
            static const int64_t tvs[] = {0, 5, 12, 99, -1};
            char *chrdef = join3(root, "src", "chrdef.c"), *light = join3(root, "src", "sel_light.c");
            for (int si = 0; si < 4; si++) {
                SrcPatchSlot slot = si < 3 ? SRC_PATCH_SLOT_INDEX(si) : SRC_PATCH_SLOT_NAME("bad");
                for (int vi = 0; vi < 5; vi++) {
                    char lab[128];
                    size_t n;
                    unsigned char *before;
                    if (si < 3) snprintf(lab, sizeof lab, "%02x E %d %lld", cid, si, (long long)evs[vi]);
                    else snprintf(lab, sizeof lab, "%02x E bad %lld", cid, (long long)evs[vi]);
                    before = grab(chrdef, &n);
                    report(lab, chrdef, before, n, src_patch_set_entry_offset(root, cid, slot, evs[vi], &W, &E));
                }
            }
            for (int si = 0; si <= 2; si += 2)
                for (int vi = 0; vi < 5; vi++) {
                    char lab[128];
                    size_t n;
                    unsigned char *before;
                    snprintf(lab, sizeof lab, "%02x T %d %lld", cid, si, (long long)tvs[vi]);
                    before = grab(light, &n);
                    report(lab, light, before, n,
                           src_patch_set_assist_type(root, cid, SRC_PATCH_SLOT_INDEX(si), tvs[vi], &W, &E));
                }
            free(chrdef);
            free(light);
        }
        free(src);
        strlist_free(&ms);
    }
    {
        static const int tcids[] = {0x05, 0x07, 0x0A, 0x12, 0x13, 0x14, 0x15, 0x1C,
                                     0x1D, 0x2D, 0x2F, 0x31, 0x32, 0x39, 0x3A};
        static const int64_t fs[] = {1234, 7, -1, 0, 40000, 0x5DC};
        for (size_t c = 0; c < sizeof tcids / sizeof tcids[0]; c++) {
            FdTimers t0 = {0};
            frame_data_extract_timer_durations(root, tcids[c], &t0);
            for (size_t i = 0; i < t0.n; i++)
                for (int fi = 0; fi < 6; fi++) {
                    FdTimers t = {0};
                    FdTimerDuration *td = NULL;
                    int64_t frames;
                    char lab[160], *path;
                    size_t n;
                    unsigned char *before;
                    frame_data_extract_timer_durations(root, tcids[c], &t);
                    for (size_t j = 0; j < t.n; j++)
                        if (!strcmp(t.v[j].macro, t0.v[i].macro)) td = &t.v[j];
                    if (!td) util_die("timer %s is gone", t0.v[i].macro);
                    frames = fs[fi] < 0 ? td->frames : fs[fi];
                    path = join3(root, "src", td->file);
                    snprintf(lab, sizeof lab, "%02x F %s %lld", tcids[c], td->macro, (long long)frames);
                    before = grab(path, &n);
                    report(lab, path, before, n, src_patch_set_timer_frames(root, td, frames, &W, &E));
                    printf("  td %lld %lld\n", (long long)td->frames, (long long)td->value_len);
                    free(path);
                    frame_data_timers_free(&t);
                }
            frame_data_timers_free(&t0);
        }
    }
    strlist_free(&W);
    return 0;
}
