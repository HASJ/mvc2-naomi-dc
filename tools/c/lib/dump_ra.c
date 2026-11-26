/* dump_ra.c: see dump_ra.h. */
#include "dump_ra.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void dump_ra_rearm(StrBuf *sb, const Rearm *r)
{
    sb_printf(sb, "%s %lld ", rearm_signal_name(r->signal), (long long)r->mask);
    if (r->atck_kind == REARM_ATCK_NONE) sb_puts(sb, "-");
    else if (r->atck_kind == REARM_ATCK_SIGNAL) sb_puts(sb, "signal");
    else sb_printf(sb, "%lld", (long long)r->atck);
    sb_printf(sb, " %lld %lld %s ", (long long)r->late, (long long)r->line, r->func);
    if (!r->has_values) {
        sb_puts(sb, "-");
        return;
    }
    for (size_t i = 0; i < r->n_values; i++) sb_printf(sb, "%s%lld", i ? "," : "", (long long)r->values[i]);
}

void dump_ra_rearms(StrBuf *sb, bool ok, const RearmList *l)
{
    if (!ok) {
        sb_puts(sb, "None");
        return;
    }
    sb_puts(sb, "[");
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_puts(sb, "; ");
        dump_ra_rearm(sb, &l->v[i]);
    }
    sb_puts(sb, "]");
}

void dump_ra_advantage(StrBuf *sb, bool ok, const FdAdvantage *a)
{
    if (!ok) {
        sb_puts(sb, "None");
        return;
    }
    sb_puts(sb, "adv ");
    if (a->has_blockstun) sb_printf(sb, "%lld ", (long long)a->blockstun);
    else sb_puts(sb, "None ");
    if (a->has_hitstun) sb_printf(sb, "%lld ", (long long)a->hitstun);
    else sb_puts(sb, "None ");
    sb_printf(sb, "%s %s %s", a->on_block, a->on_hit, a->has_reaction ? a->reaction : "None");
}

void dump_ra_last_hit(StrBuf *sb, bool ok, const RearmLastHit *h)
{
    if (!ok) {
        sb_puts(sb, "None");
        return;
    }
    sb_printf(sb, "hit %lld %lld %lld ", (long long)h->tick, (long long)h->row, (long long)h->atck);
    for (size_t i = 0; i < h->n_atcks; i++) sb_printf(sb, "%s%lld", i ? "," : "", (long long)h->atcks[i]);
}

void dump_ra_logs(StrBuf *sb, size_t from_rearm, size_t from_ct)
{
    for (size_t i = from_rearm; i < rearm_unknown_log.n; i++)
        sb_printf(sb, "log %s\t%s\n", rearm_unknown_log.v[i].name, rearm_unknown_log.v[i].text);
    for (size_t i = from_ct; i < code_timing_unknown_log.n; i++)
        sb_printf(sb, "ctlog %s\t%s\n", code_timing_unknown_log.v[i].name, code_timing_unknown_log.v[i].text);
}

/* _KEY_ORDER of frame_data */
static const char *const KEY_ORDER[4] = {"KEY_BACK", "KEY_FORWARD", "KEY_UP", "KEY_DOWN"};

size_t dump_ra_sweep(const char *root, const char *out_dir, int64_t char_id)
{
    StrBuf sb;
    char name[16], *path;
    size_t calls = 0;
    sb_init(&sb);
    for (int64_t g = 7; g <= 12; g++) {
        int64_t levers[16];
        size_t nl = 0;
        for (unsigned set = 0; set < 16; set++) {
            StrList keys = {0};
            int64_t lv;
            bool dup = false;
            for (unsigned b = 0; b < 4; b++)
                if (set & (1u << b)) strlist_push(&keys, KEY_ORDER[b]);
            lv = rearm_lever_of(g, &keys);
            strlist_free(&keys);
            for (size_t i = 0; i < nl && !dup; i++) dup = levers[i] == lv;
            if (!dup) levers[nl++] = lv;
        }
        for (int64_t no = 0; no < 3; no++) {
            for (size_t i = 0; i < nl; i++) {
                RearmList l;
                size_t r0 = rearm_unknown_log.n, c0 = code_timing_unknown_log.n;
                bool ok = rearm_normal_rearm(char_id, g, no, levers[i], root, false, &l);
                sb_printf(&sb, "nr %02llx %lld %lld %lld ", (long long)char_id, (long long)g, (long long)no, (long long)levers[i]);
                dump_ra_rearms(&sb, ok, &l);
                sb_puts(&sb, "\n");
                dump_ra_logs(&sb, r0, c0);
                rearm_list_free(&l);
                r0 = rearm_unknown_log.n;
                c0 = code_timing_unknown_log.n;
                ok = rearm_normal_prm_clear(char_id, g, no, levers[i], root);
                sb_printf(&sb, "pc %02llx %lld %lld %lld %s\n", (long long)char_id, (long long)g, (long long)no, (long long)levers[i],
                          ok ? "True" : "False");
                dump_ra_logs(&sb, r0, c0);
                calls += 2;
            }
        }
    }
    snprintf(name, sizeof name, "%02llx.txt", (long long)char_id);
    path = util_path_join(out_dir, name);
    if (!util_mkdirs(out_dir) || !util_write_bytes(path, sb.s, sb.len)) util_die("ra_dump: cannot write %s", path);
    free(path);
    sb_free(&sb);
    return calls;
}
