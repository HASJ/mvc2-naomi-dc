/* dump_fd3: the dump of frame_data_cmd, compared with handoff/py/fd3_dump.py.
 *
 * <out>/charXX.txt of one character is, line by line ("\n" after each):
 *   # frame_data fd3 dump of character XX
 *   == extract_plain_normals n=<n>
 *   plain <fgrp> <level> = <group> <anim> sym=<s> atck=<n|None>              one per entry, in the dict's order
 *   == range_normal_variants
 *   rnv <group> <level> n=<n>[ <name>,<anim>,<hit>]...                        group 7..12, level 0..2
 *   == extract_command_normals n=<n>
 *   cn command=<s> | name=<s> | func=<s> | case=<n> | stance=<w> | pk=<n> | keys=<k,k> | group=<n> | anim=<n> |
 *      atck_no=<n|None> | atck_sym=<s> | chain_tbl=<s> | condition=<s> | button=<w> | state=<g>:<a>   (one line)
 *   == extract_extra_throws n=<n>
 *   throw command=<s> | name=<s> | kind=<w> | func=<s>
 *   == extract_target_combos default n=<n>                                    commands=None
 *   tc starter=<s> | notation=<s> | starter_func=<s> | start=<g>:<a>:<n|None> | last=<g>:<a>:<n|None> | steps=<n>
 *     step <button> <group> <anim> <atck_no|None> sym=<s>                     (two spaces before "step")
 *   == extract_target_combos commands n=<n>                                   commands = the command normals above
 *   (the same tc and step lines)
 * <s> is the text with every byte outside 0x20 .. 0x7e, and the backslash, as \xNN. */
#include "dump_fd3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_data_cmd.h"

/* s(text) */
static void put_s(StrBuf *sb, const char *t)
{
    for (const unsigned char *p = (const unsigned char *)t; *p; p++) {
        if (*p >= 0x20 && *p < 0x7f && *p != '\\') sb_putc(sb, (char)*p);
        else sb_printf(sb, "\\x%02x", *p);
    }
}

/* n(v) */
static void put_n(StrBuf *sb, bool has, int64_t v)
{
    if (has) sb_printf(sb, "%lld", (long long)v);
    else sb_puts(sb, "None");
}

static void put_combos(StrBuf *sb, const char *title, const FdTargetComboVec *got)
{
    sb_printf(sb, "== extract_target_combos %s n=%zu\n", title, got->n);
    for (size_t i = 0; i < got->n; i++) {
        const FdTargetCombo *c = &got->v[i];
        int64_t g, a, at;
        bool has;
        frame_data_target_combo_last(c, &g, &a, &has, &at);
        sb_puts(sb, "tc starter=");
        put_s(sb, c->starter);
        sb_puts(sb, " | notation=");
        put_s(sb, c->notation);
        sb_puts(sb, " | starter_func=");
        put_s(sb, c->starter_func);
        sb_printf(sb, " | start=%lld:%lld:", (long long)c->start_group, (long long)c->start_anim);
        put_n(sb, c->has_start_atck, c->start_atck);
        sb_printf(sb, " | last=%lld:%lld:", (long long)g, (long long)a);
        put_n(sb, has, at);
        sb_printf(sb, " | steps=%zu\n", c->steps.n);
        for (size_t j = 0; j < c->steps.n; j++) {
            const FdComboStep *st = &c->steps.v[j];
            sb_printf(sb, "  step %s %lld %lld ", st->button, (long long)st->group, (long long)st->anim);
            put_n(sb, st->has_atck_no, st->atck_no);
            sb_puts(sb, " sym=");
            put_s(sb, st->atck_sym);
            sb_putc(sb, '\n');
        }
    }
}

void dump_fd3_char(StrBuf *sb, const char *root, int64_t cid)
{
    sb_printf(sb, "# frame_data fd3 dump of character %02llx\n", (long long)cid);
    FdPlainNormalVec plain = frame_data_extract_plain_normals(root, cid);
    sb_printf(sb, "== extract_plain_normals n=%zu\n", plain.n);
    for (size_t i = 0; i < plain.n; i++) {
        const FdPlainNormal *p = &plain.v[i];
        sb_printf(sb, "plain %lld %lld = %lld %lld sym=", (long long)p->fgrp, (long long)p->level, (long long)p->group, (long long)p->anim);
        put_s(sb, p->atck_sym);
        sb_puts(sb, " atck=");
        put_n(sb, p->has_atck_no, p->atck_no);
        sb_putc(sb, '\n');
    }
    frame_data_plain_normals_free(&plain);

    sb_puts(sb, "== range_normal_variants\n");
    for (int64_t group = 7; group < 13; group++) {
        for (int64_t level = 0; level < 3; level++) {
            FdRangeVariant v[2];
            size_t n = frame_data_range_normal_variants(cid, group, level, v);
            sb_printf(sb, "rnv %lld %lld n=%zu", (long long)group, (long long)level, n);
            for (size_t k = 0; k < n; k++) sb_printf(sb, " %s,%lld,%lld", v[k].name, (long long)v[k].anim, (long long)v[k].hit);
            sb_putc(sb, '\n');
        }
    }

    FdCommandNormalVec cmds = frame_data_extract_command_normals(root, cid);
    sb_printf(sb, "== extract_command_normals n=%zu\n", cmds.n);
    for (size_t i = 0; i < cmds.n; i++) {
        const FdCommandNormal *c = &cmds.v[i];
        sb_puts(sb, "cn command=");
        put_s(sb, c->command);
        sb_puts(sb, " | name=");
        put_s(sb, c->name);
        sb_puts(sb, " | func=");
        put_s(sb, c->func);
        sb_printf(sb, " | case=%lld | stance=%s | pk=%lld | keys=", (long long)c->kase, c->stance, (long long)c->pk);
        for (size_t k = 0; k < c->nkeys; k++) {
            if (k) sb_putc(sb, ',');
            sb_puts(sb, c->keys[k]);
        }
        sb_printf(sb, " | group=%lld | anim=%lld | atck_no=", (long long)c->group, (long long)c->anim);
        put_n(sb, c->has_atck_no, c->atck_no);
        sb_puts(sb, " | atck_sym=");
        put_s(sb, c->atck_sym);
        sb_puts(sb, " | chain_tbl=");
        put_s(sb, c->chain_tbl);
        sb_puts(sb, " | condition=");
        put_s(sb, c->condition);
        char *button = frame_data_command_normal_button(c), *state = frame_data_command_normal_state(c);
        sb_printf(sb, " | button=%s | state=%s\n", button, state);
        free(button);
        free(state);
    }

    FdExtraThrowVec throws = frame_data_extract_extra_throws(root, cid);
    sb_printf(sb, "== extract_extra_throws n=%zu\n", throws.n);
    for (size_t i = 0; i < throws.n; i++) {
        const FdExtraThrow *t = &throws.v[i];
        sb_puts(sb, "throw command=");
        put_s(sb, t->command);
        sb_puts(sb, " | name=");
        put_s(sb, t->name);
        sb_printf(sb, " | kind=%s | func=", t->kind);
        put_s(sb, t->func);
        sb_putc(sb, '\n');
    }
    frame_data_extra_throws_free(&throws);

    FdTargetComboVec tc = frame_data_extract_target_combos(root, cid, NULL);
    put_combos(sb, "default", &tc);
    frame_data_target_combos_free(&tc);
    tc = frame_data_extract_target_combos(root, cid, &cmds);
    put_combos(sb, "commands", &tc);
    frame_data_target_combos_free(&tc);
    frame_data_command_normals_free(&cmds);
}

int dump_fd3(const char *root, const char *out, const char *chars)
{
    StrList ids = {0};
    if (chars) {
        ids = util_py_split(chars, ",");
    } else {
        for (int c = 0; c < 0x3B; c++) {
            char b[8];
            snprintf(b, sizeof b, "%02x", c);
            strlist_push(&ids, b);
        }
    }
    int rc = 0;
    for (size_t i = 0; i < ids.n; i++) {
        int64_t cid;
        if (!util_py_int(ids.v[i], 16, &cid)) util_die("bad character id %s", ids.v[i]);
        StrBuf sb;
        sb_init(&sb);
        dump_fd3_char(&sb, root, cid);
        char name[32];
        snprintf(name, sizeof name, "char%02llx.txt", (long long)cid);
        char *path = util_path_join(out, name);
        char *text = sb_take(&sb);
        if (!util_write_bytes(path, text, strlen(text))) {
            fprintf(stderr, "cannot write %s\n", path);
            rc = 1;
        }
        free(text);
        free(path);
    }
    strlist_free(&ids);
    return rc;
}
