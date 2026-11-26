/* dump_fd: the frame_data dumps, compared with handoff/py/fd_load_dump.py. Plain text, \n line ends.
 *
 * load/charXX.txt, for each character XX (two lower-case hex digits):
 *   # frame_data load dump of character XX
 *   pl_dat_path <path of pl_dat_path(XX, default_disc_dir(root)), relative to root, with />
 *   == load_char_binary            then a data block
 *   == from_char_data              then a data block (from_char_data of c_data load_character)
 *   and, when the disc file exists:
 *   == read_char_part              a part block of read_char_part(part 5, XX)
 *   == read_char_part 34           the same with the char id 0x34 (32 spr_prm rows)
 *   == _read_group_tables          a group block of _read_group_tables(part 5, char_tbl), then
 *   _is_alias_group g:0|1 ...      for every key in order
 *   == _read_group_tables reversed the same on the char_tbl reversed
 *   == read_flat_rows_binary       a flat block of read_flat_rows_binary(part 5, the part's group_tables and anims)
 *   == read_frame_boxes part N     n <count>, then fbox lines, for N = 5 to 8
 *   == read_hit_data part N        n <count>, then hit lines
 *   and in every case:
 *   == read_flat_rows_source       a flat block of read_flat_rows_source(cd, from_char_data's anims)
 *   == _is_alias_group source      _is_alias_group g:0|1 over from_char_data's group_tables
 *
 * A data block (every field of PlDatCharData, then its methods):
 *   char_id <n> / source <s> / spr_prm <n> and spr <8 values> lines / char_tbl <n> <values>
 *   a group block: group_tables <n>, then group <g> same=<first key holding the same list> n=<len> <values>
 *   anims <n>, then anim <g> <a> <n> and a row line per frame ("  " before it)
 *   frame_boxes <n> and fbox <8 values> lines / hit_data <n> and hit <28 values> |<comment> lines
 *   path None | path <relative, with />
 *   a flat block: rows <n>, row <i> <row line>; start <n>, start <g> <a> <i>; loop <n>, loop <i> <target>
 *   image None | image <len> <fnv1a64>
 *   frame_box -1 <fbox> | <len> <fbox of frame_box(len)>
 *   hit_oob None|obj None|obj <hit(0) or None>
 *   anim_count <anim_count(g) for g = -1 .. 64>
 *   has_anim <0|1 for g = 0 .. 29, a = 0 .. 7>
 *   frames_missing <len(frames(99, 0))>
 * A row line: CG|EF prm ftype ctr end spr prio shadow atck flag1 se zoom unk flag2 rival box
 *   dur=<frame_duration ticks>,<hold 0|1> dur7=<the same with hold_dur 7> act=<frame_is_active>,<without the ATK flag>
 *   (the part and flat blocks of the lower functions test with no frame boxes).
 * A comment escapes every byte outside 0x20 .. 0x7e, and the backslash, as \xNN.
 *
 * fail/cases.txt: "== case <name> <id>", then "raised <Python exception>" or "ok" and a data block. */
#include "dump_fd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "constants.h"
#include "frame_data.h"
#include "pl_dat.h"
#include "pyfloat.h"
#include "util.h"

static void put_row(StrBuf *o, const CGFrame *fr, const FrameBox *boxes, size_t n_boxes)
{
    bool h, h7;
    int64_t d = frame_data_frame_duration(fr, FRAME_DATA_HOLD_DUR, &h), d7 = frame_data_frame_duration(fr, 7, &h7);
    sb_printf(o, "%s %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld dur=%lld,%d dur7=%lld,%d act=%d,%d",
              fr->is_ef ? "EF" : "CG", (long long)fr->prm, (long long)fr->ftype, (long long)fr->ctr, (long long)fr->end,
              (long long)fr->spr, (long long)fr->prio, (long long)fr->shadow, (long long)fr->atck, (long long)fr->flag1,
              (long long)fr->se, (long long)fr->zoom, (long long)fr->unk, (long long)fr->flag2, (long long)fr->rival,
              (long long)fr->box, (long long)d, h ? 1 : 0, (long long)d7, h7 ? 1 : 0,
              frame_data_frame_is_active(fr, boxes, n_boxes, true) ? 1 : 0, frame_data_frame_is_active(fr, boxes, n_boxes, false) ? 1 : 0);
}

static void put_fbox(StrBuf *o, const FrameBox *b)
{
    sb_printf(o, "%lld %lld %lld %lld %lld %lld %lld %lld", (long long)b->atck_box, (long long)b->atck_box2, (long long)b->body_box0,
              (long long)b->body_box1, (long long)b->body_box2, (long long)b->body_box3, (long long)b->catch_box,
              (long long)b->catch_box2);
}

static void put_hit(StrBuf *o, const HitData *h)
{
    for (int k = 0; k < C_DATA_HIT_DATA_FIELDS; k++) sb_printf(o, "%s%lld", k ? " " : "", (long long)h->v[k]);
    sb_puts(o, " |");
    for (const unsigned char *p = (const unsigned char *)(h->comment ? h->comment : ""); *p; p++) {
        if (*p >= 0x20 && *p < 0x7f && *p != '\\') sb_putc(o, (char)*p);
        else sb_printf(o, "\\x%02x", *p);
    }
}

static void put_group_tables(StrBuf *o, const FdGroupTables *gt)
{
    sb_printf(o, "group_tables %zu\n", gt->groups.n);
    for (size_t i = 0; i < gt->groups.n; i++) {
        const FdGroup *e = &gt->groups.v[i];
        const IntVec *l = &gt->lists.v[e->list];
        int64_t same = e->group;
        for (size_t k = 0; k < gt->groups.n; k++)
            if (gt->groups.v[k].list == e->list) {
                same = gt->groups.v[k].group;
                break;
            }
        sb_printf(o, "group %lld same=%lld n=%zu ", (long long)e->group, (long long)same, l->n);
        for (size_t k = 0; k < l->n; k++) sb_printf(o, "%s%lld", k ? " " : "", (long long)l->v[k]);
        sb_putc(o, '\n');
    }
}

static void put_anims(StrBuf *o, const FdAnims *an, const FrameBox *boxes, size_t n_boxes)
{
    sb_printf(o, "anims %zu\n", an->v.n);
    for (size_t i = 0; i < an->v.n; i++) {
        const FdAnim *a = &an->v.v[i];
        sb_printf(o, "anim %lld %lld %zu\n", (long long)a->group, (long long)a->anim, a->frames.n);
        for (size_t k = 0; k < a->frames.n; k++) {
            sb_puts(o, "  ");
            put_row(o, &a->frames.v[k], boxes, n_boxes);
            sb_putc(o, '\n');
        }
    }
}

static void put_flat(StrBuf *o, const FdFrames *rows, const FdI64Map *start, const FdI64Map *loop, const FrameBox *boxes,
                     size_t n_boxes)
{
    sb_printf(o, "rows %zu\n", rows->n);
    for (size_t i = 0; i < rows->n; i++) {
        sb_printf(o, "row %zu ", i);
        put_row(o, &rows->v[i], boxes, n_boxes);
        sb_putc(o, '\n');
    }
    sb_printf(o, "start %zu\n", start->n);
    for (size_t i = 0; i < start->n; i++)
        sb_printf(o, "start %lld %lld %lld\n", (long long)frame_data_ga_group(start->ent[i].key),
                  (long long)frame_data_ga_anim(start->ent[i].key), (long long)start->ent[i].val);
    sb_printf(o, "loop %zu\n", loop->n);
    for (size_t i = 0; i < loop->n; i++) sb_printf(o, "loop %lld %lld\n", (long long)loop->ent[i].key, (long long)loop->ent[i].val);
}

static void put_spr_prm(StrBuf *o, const FdSprPrmVec *v)
{
    sb_printf(o, "spr_prm %zu\n", v->n);
    for (size_t i = 0; i < v->n; i++) {
        sb_puts(o, "spr");
        for (int k = 0; k < 8; k++) sb_printf(o, " %lld", (long long)v->v[i].row[k]);
        sb_putc(o, '\n');
    }
}

static void put_char_tbl(StrBuf *o, const IntVec *t)
{
    sb_printf(o, "char_tbl %zu ", t->n);
    for (size_t i = 0; i < t->n; i++) sb_printf(o, "%s%lld", i ? " " : "", (long long)t->v[i]);
    sb_putc(o, '\n');
}

static void put_char_part(StrBuf *o, const FdCharPart *p)
{
    put_spr_prm(o, &p->spr_prm);
    put_char_tbl(o, &p->char_tbl);
    put_group_tables(o, &p->group_tables);
    put_anims(o, &p->anims, NULL, 0);
}

static void put_alias(StrBuf *o, const FdGroupTables *gt)
{
    sb_puts(o, "_is_alias_group ");
    for (size_t i = 0; i < gt->groups.n; i++)
        sb_printf(o, "%s%lld:%d", i ? " " : "", (long long)gt->groups.v[i].group, frame_data_is_alias_group(gt, gt->groups.v[i].group) ? 1 : 0);
    sb_putc(o, '\n');
}

/* path relative to root, with / (Path.relative_to(root).as_posix()); the program stops when root is not a prefix. */
static void put_rel_path(StrBuf *o, const char *path, const char *root)
{
    char *p = util_replace(path, "\\", "/"), *r = util_replace(root, "\\", "/");
    size_t n = strlen(r);
    while (n && r[n - 1] == '/') n--;
    if (strncmp(p, r, n) || p[n] != '/') util_die("%s is not under %s", path, root);
    sb_puts(o, p + n + 1);
    free(p);
    free(r);
}

void dump_fd_data(StrBuf *o, const FdPlDatCharData *d, const char *root)
{
    FrameBox fb;
    const HitData *h, *h2, *h0;
    sb_printf(o, "char_id %lld\n", (long long)d->char_id);
    sb_printf(o, "source %s\n", d->source);
    put_spr_prm(o, &d->spr_prm);
    put_char_tbl(o, &d->char_tbl);
    put_group_tables(o, &d->group_tables);
    put_anims(o, &d->anims, d->frame_boxes.v, d->frame_boxes.n);
    sb_printf(o, "frame_boxes %zu\n", d->frame_boxes.n);
    for (size_t i = 0; i < d->frame_boxes.n; i++) {
        sb_puts(o, "fbox ");
        put_fbox(o, &d->frame_boxes.v[i]);
        sb_putc(o, '\n');
    }
    sb_printf(o, "hit_data %zu\n", d->hit_data.n);
    for (size_t i = 0; i < d->hit_data.n; i++) {
        sb_puts(o, "hit ");
        put_hit(o, &d->hit_data.v[i]);
        sb_putc(o, '\n');
    }
    if (!d->path) sb_puts(o, "path None\n");
    else {
        sb_puts(o, "path ");
        put_rel_path(o, d->path, root);
        sb_putc(o, '\n');
    }
    put_flat(o, &d->rows, &d->start, &d->loop, d->frame_boxes.v, d->frame_boxes.n);
    if (!d->has_image) sb_puts(o, "image None\n");
    else sb_printf(o, "image %zu %016llx\n", d->image_len, (unsigned long long)util_fnv1a64(d->image ? (const void *)d->image : "", d->image_len));
    sb_puts(o, "frame_box -1 ");
    fb = frame_data_frame_box(d, -1);
    put_fbox(o, &fb);
    sb_printf(o, " | %zu ", d->frame_boxes.n);
    fb = frame_data_frame_box(d, (int64_t)d->frame_boxes.n);
    put_fbox(o, &fb);
    sb_putc(o, '\n');
    h = frame_data_hit(d, -1);
    h2 = frame_data_hit(d, (int64_t)d->hit_data.n);
    h0 = frame_data_hit(d, 0);
    sb_printf(o, "hit_oob %s %s ", h ? "obj" : "None", h2 ? "obj" : "None");
    if (h0) put_hit(o, h0);
    else sb_puts(o, "None");
    sb_putc(o, '\n');
    sb_puts(o, "anim_count");
    for (int64_t g = -1; g < 65; g++) sb_printf(o, " %lld", (long long)frame_data_anim_count(d, g));
    sb_puts(o, "\nhas_anim ");
    for (int64_t g = 0; g < 30; g++)
        for (int64_t a = 0; a < 8; a++) sb_putc(o, frame_data_has_anim(d, g, a) ? '1' : '0');
    sb_printf(o, "\nframes_missing %zu\n", frame_data_frames(d, 99, 0)->n);
}

static bool write_out(const char *dir, const char *name, const StrBuf *o)
{
    char *path = util_path_join(dir, name);
    bool ok = util_write_bytes(path, o->s, o->len);
    if (!ok) fprintf(stderr, "error: cannot write %s\n", path);
    free(path);
    return ok;
}

static void dump_char(const char *root, int64_t cid, StrBuf *o)
{
    char *disc = frame_data_default_disc_dir(root), *p = frame_data_pl_dat_path(cid, disc), *err = NULL;
    FdPlDatCharData db, ds;
    CharSourceData cd;
    FdStatus st;
    FdFlatRows flat;
    sb_printf(o, "# frame_data load dump of character %02llx\n", (long long)cid);
    sb_puts(o, "pl_dat_path ");
    put_rel_path(o, p, root);
    sb_puts(o, "\n== load_char_binary\n");
    st = frame_data_load_char_binary(root, cid, NULL, &db, &err);
    if (st != FD_OK) util_die("load_char_binary %02llx: %s: %s", (long long)cid, frame_data_status_exc(st), err);
    dump_fd_data(o, &db, root);
    sb_puts(o, "== from_char_data\n");
    if (!c_data_load_character(root, cid, &cd, &err)) util_die("load_character %02llx: %s", (long long)cid, err);
    frame_data_from_char_data(cid, &cd, &ds);
    dump_fd_data(o, &ds, root);
    if (util_file_exists(p)) {
        PlDatArchive arc;
        char msg[512];
        FdCharPart part, part34;
        FdGroupTables gt, gt2;
        int64_t *rev;
        if (!pl_dat_open(&arc, p, msg, sizeof msg)) util_die("%s", msg);
        {
            const uint8_t *b5 = arc.parts[5].ptr;
            size_t n5 = arc.parts[5].len;
            sb_puts(o, "== read_char_part\n");
            frame_data_read_char_part(b5, n5, cid, &part);
            put_char_part(o, &part);
            sb_puts(o, "== read_char_part 34\n");
            frame_data_read_char_part(b5, n5, 0x34, &part34);
            put_char_part(o, &part34);
            frame_data_char_part_free(&part34);
            sb_puts(o, "== _read_group_tables\n");
            frame_data_read_group_tables(b5, n5, part.char_tbl.v, part.char_tbl.n, &gt);
            put_group_tables(o, &gt);
            put_alias(o, &gt);
            frame_data_group_tables_free(&gt);
            sb_puts(o, "== _read_group_tables reversed\n");
            rev = util_xmalloc((part.char_tbl.n ? part.char_tbl.n : 1) * sizeof *rev);
            for (size_t i = 0; i < part.char_tbl.n; i++) rev[i] = part.char_tbl.v[part.char_tbl.n - 1 - i];
            frame_data_read_group_tables(b5, n5, rev, part.char_tbl.n, &gt2);
            put_group_tables(o, &gt2);
            put_alias(o, &gt2);
            frame_data_group_tables_free(&gt2);
            free(rev);
            sb_puts(o, "== read_flat_rows_binary\n");
            frame_data_read_flat_rows_binary(b5, n5, &part.group_tables, &part.anims, &flat);
            put_flat(o, &flat.rows, &flat.start, &flat.loop, NULL, 0);
            frame_data_flat_rows_free(&flat);
            frame_data_char_part_free(&part);
        }
        for (int i = 5; i <= 8; i++) {
            FrameBoxVec fb = {0};
            HitDataVec hd = {0};
            sb_printf(o, "== read_frame_boxes part %d\n", i);
            frame_data_read_frame_boxes(arc.parts[i].ptr, arc.parts[i].len, &fb);
            sb_printf(o, "n %zu\n", fb.n);
            for (size_t k = 0; k < fb.n; k++) {
                sb_puts(o, "fbox ");
                put_fbox(o, &fb.v[k]);
                sb_putc(o, '\n');
            }
            VEC_FREE(&fb);
            sb_printf(o, "== read_hit_data part %d\n", i);
            frame_data_read_hit_data(arc.parts[i].ptr, arc.parts[i].len, &hd);
            sb_printf(o, "n %zu\n", hd.n);
            for (size_t k = 0; k < hd.n; k++) {
                sb_puts(o, "hit ");
                put_hit(o, &hd.v[k]);
                sb_putc(o, '\n');
            }
            frame_data_hit_data_free(&hd);
        }
        pl_dat_close(&arc);
    }
    sb_puts(o, "== read_flat_rows_source\n");
    frame_data_read_flat_rows_source(&cd, &ds.anims, &flat);
    put_flat(o, &flat.rows, &flat.start, &flat.loop, NULL, 0);
    frame_data_flat_rows_free(&flat);
    sb_puts(o, "== _is_alias_group source\n");
    put_alias(o, &ds.group_tables);
    frame_data_free(&db);
    frame_data_free(&ds);
    c_data_free(&cd);
    free(disc);
    free(p);
}

int dump_fd_load(const char *root, const char *out_dir, const char *chars)
{
    char *dir = util_path_join(out_dir, "load");
    int rc = 0;
    StrList ids = {0};
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    if (chars) ids = util_py_split(chars, ",");
    else
        for (int c = 0; c < 0x3b; c++) {
            char b[8];
            snprintf(b, sizeof b, "%02x", c);
            strlist_push(&ids, b);
        }
    for (size_t i = 0; i < ids.n; i++) {
        int64_t cid;
        char name[32];
        StrBuf o;
        if (!util_py_int(ids.v[i], 16, &cid)) util_die("bad character id %s", ids.v[i]);
        sb_init(&o);
        dump_char(root, cid, &o);
        snprintf(name, sizeof name, "char%02llx.txt", (long long)cid);
        if (!write_out(dir, name, &o)) rc = 1;
        sb_free(&o);
    }
    strlist_free(&ids);
    free(dir);
    return rc;
}

/* The failure cases of handoff/py/fd_load_dump.py, in its order: name, char id, disc folder under root (NULL: the
 * default one). */
static const struct {
    const char *name;
    int64_t cid;
    const char *disc;
} fail_cases[] = {
    {"missing_bin", 0x00, "disc_empty"}, {"tiny_bin", 0x01, NULL},     {"half_bin", 0x02, NULL},     {"cut_part5", 0x03, NULL},
    {"dir_bin", 0x04, NULL},             {"src_no_spr", 0x05, NULL},   {"src_no_tbl", 0x06, NULL},   {"src_no_fbox", 0x07, NULL},
    {"src_no_hitdt", 0x08, NULL},        {"header_only", 0x09, NULL},  {"part5_tiny", 0x0A, NULL},   {"no_file_no_data", 0x3B, NULL},
};

int dump_fd_fail(const char *root, const char *out_dir)
{
    char *dir = util_path_join(out_dir, "fail");
    StrBuf o;
    int rc = 0;
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    sb_init(&o);
    sb_puts(&o, "# frame_data failure cases\n");
    for (size_t i = 0; i < sizeof fail_cases / sizeof fail_cases[0]; i++) {
        FdPlDatCharData d;
        char *err = NULL, *disc = fail_cases[i].disc ? util_path_join(root, fail_cases[i].disc) : NULL;
        FdStatus st;
        sb_printf(&o, "== case %s %02llx\n", fail_cases[i].name, (long long)fail_cases[i].cid);
        st = frame_data_load_char_binary(root, fail_cases[i].cid, disc, &d, &err);
        free(disc);
        if (st != FD_OK) {
            sb_printf(&o, "raised %s\n", frame_data_status_exc(st));
            fprintf(stderr, "case %s: %s\n", fail_cases[i].name, err);
            free(err);
            continue;
        }
        sb_puts(&o, "ok\n");
        dump_fd_data(&o, &d, root);
        frame_data_free(&d);
    }
    if (!write_out(dir, "cases.txt", &o)) rc = 1;
    sb_free(&o);
    free(dir);
    return rc;
}

/* ==== the fd1 section (Task FD1): compared with handoff/py/fd1_dump.py ====
 *
 * fd1/charXX.txt, for each character XX, from load_char_binary(root, XX):
 *   # frame_data fd1 dump of character XX
 *   == anim <g> <a> <n frames>            for each animation, in the order of anims, then:
 *   seq <timing>                          compute_sequence_timing(frames, boxes, 30, True)
 *   seq0 <timing>                         the same with count_atk_flag False (the generator's call)
 *   seq7 <timing>                         hold_dur 7, count_atk_flag True
 *   fts <0|1> <timing>                    _first_tick_spent(seq0): 0 where it returns seq0 itself
 *   shift <timing>                        _shifted(seq0, 2)
 *   chain1 <g,a;...> inv1 <f-l;...> lab1 <label>   move_chain, invuln_spans, invuln_label of [(g, a, False)]
 *   chain3 ... inv3 ... lab3 ...          the same of the previous two animations and this one, eff = g in EF_GROUPS
 *   rs None|<v,v,...>                     row_starts(seq0)
 *   gain <row> <stop> <with image> <without>   hit_stop_gain(seq0.rows, row, stop, image, ofs) for row in {0, hit_row,
 *                                         last} (once each, in that order) and stop in {1, 13}; image is the
 *                                         character's Part 5 and ofs group_tables[g][a] (-1 when g is an EF group or
 *                                         has no such entry)
 *   == adv <anim index> <hit index>       for each (attacking animation, hit) pair: the attacking animations (seq0
 *                                         is_attack) with the hit k % n_hits, then each hit j with the attacking
 *                                         animation j % n_att, each pair once, in that order. Then:
 *   a0 <adv>   compute_advantage(t, hit, ref) where t is seq0 with the image and ofs above, ref the damage_durations of
 *              character 00
 *   a1 <adv>   stop_steps False
 *   a2 <adv>   hit_tick t.hit_tick + 1, hit_row t.hit_row, other_hits [hit (j+1) % n, hit (j+2) % n]
 *   a3 <adv>   hit_tick t.hit_tick, hit_row None
 *   a4 <adv>   t a projectile, shot (owner_stop False, lag 1, rearm_hits 3, rearm_period 5, rearm_pre_dec True)
 *   a5 <adv>   t a projectile, shot (owner_stop True, lag 0, rearm_hits 2, rearm_period None, rearm_pre_dec False)
 *   hit <j> props=<a|b> none=<a|b> rt=<tag|None> dan=<n>,<n> dm=<n>   derive_properties with the hit and with None,
 *              reaction_tag, damage_anim_no (standing, crouching), dm_no_of; for each hit
 *   phys <whiff> <physics>   compute_move_physics of each distinct hit tuple (first appearance order) for whiff in
 *              None, 0, 5
 *   dd <a>=<ticks>;...                    damage_durations
 *   cdef<depth> <macro>=<a|b>;...         code_defense at depth 3 and 0
 *   fb <name> <body length>               _function_bodies(src/s_plXX.c) when the file exists
 *   span <name> None|<start> <end>        _c_function_span of plXX_sp_assist, _unison, _zero, _atck, each followed by
 *   ps <routine> <slot> <macro> <ms0>,<ms1> <level|None> <ls0>,<ls1>|None   _personal_sites of that body
 *   assist <slot> <assist>                parse_assist_details
 *   pa <slot> <macro>|<name>              parse_assists
 *   timer <macro> <timer>                 extract_timer_durations
 *   mn <macro>=<name>                     move_names, then hum <macro>=<_humanize(macro)> for each
 *   un <slot> <macro> <level|None>        unison_entries
 *   types <a|b|...>                       assist_type_names
 *   steps <n> ofs <n>                     the lengths of the steps of _assist_types and of _assist_offsets
 *
 * A <timing>: st= act= hits= gaps= rec= tot= lae= ht= runs= fc= hb= ha= hh= rl= proj= note= hr= cite= es= raw= img= ofs=
 *   rows=<t,p,e;...> (bools 0|1, None for an absent Optional, img the image length).
 * An <adv>: bs= hs= ob= oh= re=. A <physics>: raw= chip= cr= bs= bsd= bp= bpt= gps= gpt= ang= vx= vy= peak= air= hd= kd=
 *   ma= md= mn= (floats as repr). An <assist>: macro= name= lv= kind= thcm=<a|b> thc= ofs= cm= cn= clv= str= cstr= cdiff=.
 * A <timer>: func= file= line= field= frames= fmax= vline= vcol= vlen= label= patch=.
 * Strings are escaped as in the load section. */

static void put_esc(StrBuf *o, const char *s)
{
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        if (*p >= 0x20 && *p < 0x7f && *p != '\\') sb_putc(o, (char)*p);
        else sb_printf(o, "\\x%02x", *p);
    }
}

static void put_opt(StrBuf *o, bool has, int64_t v)
{
    if (has) sb_printf(o, "%lld", (long long)v);
    else sb_puts(o, "None");
}

static void put_list(StrBuf *o, const StrList *l)
{
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_putc(o, '|');
        put_esc(o, l->v[i]);
    }
}

void dump_fd1_timing(StrBuf *o, const FdTiming *t)
{
    sb_puts(o, "st=");
    put_opt(o, t->has_startup, t->startup);
    sb_printf(o,
              " act=%lld hits=%lld gaps=%lld rec=%lld tot=%lld lae=%lld ht=%lld runs=%lld fc=%lld hb=%d ha=%d hh=%d rl=%lld"
              " proj=%d note=",
              (long long)t->active, (long long)t->active_hits, (long long)t->active_gaps, (long long)t->recovery,
              (long long)t->total, (long long)t->last_active_end, (long long)t->hit_tick, (long long)t->run_count,
              (long long)t->frame_count, t->hold_before_active, t->hold_after_active, t->has_hold,
              (long long)t->recovery_legacy, t->projectile);
    put_esc(o, t->chain_note);
    sb_printf(o, " hr=%lld cite=", (long long)t->hit_row);
    put_esc(o, t->flash_cite);
    sb_printf(o, " es=%lld raw=", (long long)t->eff_start);
    put_opt(o, t->has_raw_recovery, t->raw_recovery);
    sb_puts(o, " img=");
    put_opt(o, t->has_image, (int64_t)t->image_len);
    sb_printf(o, " ofs=%lld rows=", (long long)t->image_ofs);
    for (size_t i = 0; i < t->rows.n; i++)
        sb_printf(o, "%s%lld,%lld,%lld", i ? ";" : "", (long long)t->rows.v[i].ticks, (long long)t->rows.v[i].prm,
                  (long long)t->rows.v[i].end);
}

void dump_fd1_adv(StrBuf *o, const FdAdvantage *a)
{
    sb_puts(o, "bs=");
    put_opt(o, a->has_blockstun, a->blockstun);
    sb_puts(o, " hs=");
    put_opt(o, a->has_hitstun, a->hitstun);
    sb_puts(o, " ob=");
    put_esc(o, a->on_block);
    sb_puts(o, " oh=");
    put_esc(o, a->on_hit);
    sb_puts(o, " re=");
    if (a->has_reaction) put_esc(o, a->reaction);
    else sb_puts(o, "None");
}

void dump_fd1_physics(StrBuf *o, const ConstMovePhysics *p)
{
    const double f[8] = {p->ground_pushback_speed_dots, p->ground_pushback_total_dots, p->launch_angle_deg,
                         p->launch_vx_dots, p->launch_vy_dots, p->launch_peak_height_dots, p->launch_air_time_frames,
                         p->launch_horiz_distance_dots};
    static const char *const fn[8] = {"gps", "gpt", "ang", "vx", "vy", "peak", "air", "hd"};
    sb_printf(o, "raw=%lld chip=%lld cr=", (long long)p->raw_damage, (long long)p->chip_damage);
    put_esc(o, p->chip_reason);
    sb_printf(o, " bs=%lld bsd=%d bp=%lld bpt=%lld", (long long)p->blockstun_frames, p->blockstun_is_default,
              (long long)p->block_pushback_dots, (long long)p->block_pushback_tier);
    for (int i = 0; i < 8; i++) {
        sb_printf(o, " %s=", fn[i]);
        pyfloat_repr_sb(o, f[i]);
    }
    sb_puts(o, " kd=");
    put_esc(o, p->knockdown_label);
    sb_printf(o, " ma=%lld md=%lld mn=", (long long)p->hit_meter_attacker, (long long)p->hit_meter_defender);
    put_esc(o, p->hit_meter_note);
}

void dump_fd1_assist(StrBuf *o, const FdAssistInfo *a)
{
    sb_puts(o, "macro=");
    put_esc(o, a->macro);
    sb_puts(o, " name=");
    put_esc(o, a->name);
    sb_puts(o, " lv=");
    put_opt(o, a->has_level, a->level);
    sb_puts(o, " kind=");
    put_esc(o, a->kind);
    sb_puts(o, " thcm=");
    put_list(o, &a->thc_macros);
    sb_puts(o, " thc=");
    put_esc(o, a->thc);
    sb_puts(o, " ofs=");
    put_opt(o, a->has_offset, a->offset);
    sb_puts(o, " cm=");
    put_esc(o, a->counter_macro);
    sb_puts(o, " cn=");
    put_esc(o, a->counter_name);
    sb_puts(o, " clv=");
    put_opt(o, a->has_counter_level, a->counter_level);
    sb_printf(o, " str=%s cstr=%s cdiff=%d", frame_data_assist_strength(a), frame_data_assist_counter_strength(a),
              frame_data_assist_counter_differs(a));
}

void dump_fd1_timer(StrBuf *o, const FdTimerDuration *t)
{
    char *label = frame_data_timer_label(t);
    sb_printf(o, "func=%s file=%s line=%lld field=", t->func, t->file, (long long)t->line);
    put_esc(o, t->field);
    sb_printf(o, " frames=%lld fmax=", (long long)t->frames);
    put_opt(o, t->has_frames_max, t->frames_max);
    sb_printf(o, " vline=%lld vcol=%lld vlen=%lld label=", (long long)t->value_line, (long long)t->value_col,
              (long long)t->value_len);
    put_esc(o, label);
    sb_printf(o, " patch=%d", frame_data_timer_patchable(t));
    free(label);
}

void dump_fd1_site(StrBuf *o, const FdPersonalSite *s)
{
    sb_printf(o, "%lld ", (long long)s->slot);
    put_esc(o, s->macro);
    sb_printf(o, " %lld,%lld ", (long long)s->macro_span[0], (long long)s->macro_span[1]);
    put_opt(o, s->has_level, s->level);
    sb_putc(o, ' ');
    if (s->has_level_span) sb_printf(o, "%lld,%lld", (long long)s->level_span[0], (long long)s->level_span[1]);
    else sb_puts(o, "None");
}

void dump_fd1_spans(StrBuf *o, const FdSpanVec *s)
{
    for (size_t i = 0; i < s->n; i++)
        sb_printf(o, "%s%lld-%lld", i ? ";" : "", (long long)s->v[i].first, (long long)s->v[i].last);
}

void dump_fd1_list(StrBuf *o, const StrList *l)
{
    put_list(o, l);
}

void dump_fd1_esc(StrBuf *o, const char *s)
{
    put_esc(o, s);
}

static bool fd1_is_ef(int64_t g)
{
    for (int i = 0; i < FRAME_DATA_N_EF_GROUPS; i++)
        if (frame_data_ef_groups[i] == g) return true;
    return false;
}

static void fd1_chain(StrBuf *o, const char *tag, const FdPlDatCharData *d, const FdState *st, size_t n)
{
    FdGAVec chain = {0};
    FdSpanVec spans = {0};
    char *lab;
    frame_data_move_chain(d, st, n, FRAME_DATA_HOLD_DUR, &chain);
    frame_data_invuln_spans(d, st, n, FRAME_DATA_HOLD_DUR, &spans);
    lab = frame_data_invuln_label(spans.v, spans.n);
    sb_printf(o, "chain%s ", tag);
    for (size_t i = 0; i < chain.n; i++)
        sb_printf(o, "%s%lld,%lld", i ? ";" : "", (long long)chain.v[i].group, (long long)chain.v[i].anim);
    sb_printf(o, " inv%s ", tag);
    dump_fd1_spans(o, &spans);
    sb_printf(o, " lab%s ", tag);
    put_esc(o, lab);
    sb_putc(o, '\n');
    free(lab);
    VEC_FREE(&chain);
    VEC_FREE(&spans);
}

static int64_t fd1_ofs(const FdPlDatCharData *d, int64_t g, int64_t a)
{
    const IntVec *gt = frame_data_group_table(&d->group_tables, g);
    if (fd1_is_ef(g) || !gt || a < 0 || (uint64_t)a >= gt->n) return -1;
    return gt->v[a];
}

static void fd1_adv_line(StrBuf *o, const char *tag, const FdTiming *t, const HitData *hit, const FdI64Map *ref, int64_t ht,
                         bool has_hr, int64_t hr, const HitData *const *others, size_t n_others, const FdShotHit *shot,
                         bool steps)
{
    FdAdvantage a;
    frame_data_compute_advantage(t, hit, ref, ht, has_hr, hr, others, n_others, shot, steps, &a);
    sb_printf(o, "%s ", tag);
    dump_fd1_adv(o, &a);
    sb_putc(o, '\n');
}

typedef struct {
    size_t anim, hit;
} Fd1Pair;

static bool fd1_same_phys(const HitData *u, const HitData *h)
{
    return u->damage == h->damage && u->damage_type == h->damage_type && u->atck_kind == h->atck_kind &&
           u->damage_kind == h->damage_kind && u->vector == h->vector && u->power == h->power &&
           u->guard_time == h->guard_time && u->shc == h->shc && u->hit_flag == h->hit_flag;
}

static void fd1_anims(StrBuf *o, const FdPlDatCharData *d, FdTiming **seq0s_out, size_t *n_out)
{
    FdTiming *seq0s = util_xcalloc(d->anims.v.n ? d->anims.v.n : 1, sizeof *seq0s);
    for (size_t i = 0; i < d->anims.v.n; i++) {
        const FdAnim *an = &d->anims.v.v[i];
        FdTiming t, t7, tf, ts, *t0 = &seq0s[i];
        bool spent;
        FdState states[3];
        size_t ns = 0, nrow = 0;
        IntVec rs = {0};
        int64_t ofs = fd1_ofs(d, an->group, an->anim), rowset[3];
        sb_printf(o, "== anim %lld %lld %zu\n", (long long)an->group, (long long)an->anim, an->frames.n);
        frame_data_compute_sequence_timing(an->frames.v, an->frames.n, d->frame_boxes.v, d->frame_boxes.n,
                                           FRAME_DATA_HOLD_DUR, true, &t);
        frame_data_compute_sequence_timing(an->frames.v, an->frames.n, d->frame_boxes.v, d->frame_boxes.n,
                                           FRAME_DATA_HOLD_DUR, false, t0);
        frame_data_compute_sequence_timing(an->frames.v, an->frames.n, d->frame_boxes.v, d->frame_boxes.n, 7, true, &t7);
        sb_puts(o, "seq ");
        dump_fd1_timing(o, &t);
        sb_puts(o, "\nseq0 ");
        dump_fd1_timing(o, t0);
        sb_puts(o, "\nseq7 ");
        dump_fd1_timing(o, &t7);
        spent = frame_data_first_tick_spent(t0, &tf);
        sb_printf(o, "\nfts %d ", spent);
        dump_fd1_timing(o, &tf);
        frame_data_shifted(t0, 2, &ts);
        sb_puts(o, "\nshift ");
        dump_fd1_timing(o, &ts);
        sb_putc(o, '\n');
        states[0].group = an->group;
        states[0].anim = an->anim;
        states[0].eff = false;
        fd1_chain(o, "1", d, states, 1);
        for (size_t k = i >= 2 ? i - 2 : 0; k <= i; k++) {
            states[ns].group = d->anims.v.v[k].group;
            states[ns].anim = d->anims.v.v[k].anim;
            states[ns].eff = fd1_is_ef(d->anims.v.v[k].group);
            ns++;
        }
        fd1_chain(o, "3", d, states, ns);
        sb_puts(o, "rs ");
        if (frame_data_row_starts(t0, &rs))
            for (size_t k = 0; k < rs.n; k++) sb_printf(o, "%s%lld", k ? "," : "", (long long)rs.v[k]);
        else sb_puts(o, "None");
        sb_putc(o, '\n');
        VEC_FREE(&rs);
        {
            int64_t cand[3] = {0, t0->hit_row, (int64_t)t0->rows.n - 1};
            for (int k = 0; k < 3; k++) {
                bool dup = false;
                for (size_t m = 0; m < nrow; m++)
                    if (rowset[m] == cand[k]) dup = true;
                if (!dup) rowset[nrow++] = cand[k];
            }
        }
        for (size_t k = 0; k < nrow; k++) {
            static const int64_t stops[2] = {1, 13};
            for (int s = 0; s < 2; s++) {
                int64_t gi = frame_data_hit_stop_gain(t0->rows.v, t0->rows.n, rowset[k], stops[s], d->has_image, d->image,
                                                      d->image_len, ofs);
                int64_t gn = frame_data_hit_stop_gain(t0->rows.v, t0->rows.n, rowset[k], stops[s], false, NULL, 0, -1);
                sb_printf(o, "gain %lld %lld %lld %lld\n", (long long)rowset[k], (long long)stops[s], (long long)gi,
                          (long long)gn);
            }
        }
        t0->has_image = d->has_image;
        t0->image = d->image;
        t0->image_len = d->image_len;
        t0->image_ofs = ofs;
        frame_data_timing_free(&t);
        frame_data_timing_free(&t7);
        frame_data_timing_free(&tf);
        frame_data_timing_free(&ts);
    }
    *seq0s_out = seq0s;
    *n_out = d->anims.v.n;
}

static void fd1_advantages(StrBuf *o, const FdPlDatCharData *d, const FdTiming *seq0s, size_t n_seq, const FdI64Map *ref)
{
    VEC(size_t) att = {0};
    VEC(Fd1Pair) pairs = {0};
    size_t nh = d->hit_data.n;
    for (size_t i = 0; i < n_seq; i++)
        if (seq0s[i].has_startup) VEC_PUSH(&att, i);
    if (nh && att.n) {
        for (size_t k = 0; k < att.n; k++) {
            Fd1Pair p = {att.v[k], k % nh};
            VEC_PUSH(&pairs, p);
        }
        for (size_t j = 0; j < nh; j++) {
            Fd1Pair p = {att.v[j % att.n], j};
            bool dup = false;
            for (size_t m = 0; m < pairs.n; m++)
                if (pairs.v[m].anim == p.anim && pairs.v[m].hit == p.hit) dup = true;
            if (!dup) VEC_PUSH(&pairs, p);
        }
    }
    for (size_t k = 0; k < pairs.n; k++) {
        const FdTiming *t = &seq0s[pairs.v[k].anim];
        size_t j = pairs.v[k].hit;
        const HitData *hit = &d->hit_data.v[j];
        const HitData *others[2] = {&d->hit_data.v[(j + 1) % nh], &d->hit_data.v[(j + 2) % nh]};
        FdTiming pt;
        FdShotHit s1 = {0, true, 1, true, 3, true, 5, true}, s2 = {1, true, 0, true, 2, false, 0, false};
        sb_printf(o, "== adv %zu %zu\n", pairs.v[k].anim, j);
        fd1_adv_line(o, "a0", t, hit, ref, 0, false, 0, NULL, 0, NULL, true);
        fd1_adv_line(o, "a1", t, hit, ref, 0, false, 0, NULL, 0, NULL, false);
        fd1_adv_line(o, "a2", t, hit, ref, util_add(t->hit_tick, 1), true, t->hit_row, others, 2, NULL, true);
        fd1_adv_line(o, "a3", t, hit, ref, t->hit_tick, false, 0, NULL, 0, NULL, true);
        frame_data_timing_copy(&pt, t);
        pt.projectile = true;
        fd1_adv_line(o, "a4", &pt, hit, ref, 0, false, 0, NULL, 0, &s1, true);
        fd1_adv_line(o, "a5", &pt, hit, ref, 0, false, 0, NULL, 0, &s2, true);
        frame_data_timing_free(&pt);
    }
    VEC_FREE(&att);
    VEC_FREE(&pairs);
}

static void fd1_hits(StrBuf *o, const FdPlDatCharData *d, int64_t cid, const BounceVec *rules)
{
    VEC(size_t) uniq = {0};
    for (size_t j = 0; j < d->hit_data.n; j++) {
        const HitData *h = &d->hit_data.v[j];
        StrList p1 = {0}, p2 = {0};
        char tb[24];
        const char *rt = frame_data_reaction_tag(h, tb);
        bool dup = false;
        frame_data_derive_properties(cid, (int64_t)j, h, rules->v, rules->n, &p1);
        frame_data_derive_properties(cid, (int64_t)j, NULL, rules->v, rules->n, &p2);
        sb_printf(o, "hit %zu props=", j);
        put_list(o, &p1);
        sb_puts(o, " none=");
        put_list(o, &p2);
        sb_printf(o, " rt=%s dan=%lld,%lld dm=%lld\n", rt ? rt : "None", (long long)frame_data_damage_anim_no(h, false),
                  (long long)frame_data_damage_anim_no(h, true), (long long)frame_data_dm_no_of(h));
        strlist_free(&p1);
        strlist_free(&p2);
        for (size_t m = 0; m < uniq.n && !dup; m++) dup = fd1_same_phys(&d->hit_data.v[uniq.v[m]], h);
        if (!dup) VEC_PUSH(&uniq, j);
    }
    for (size_t m = 0; m < uniq.n; m++) {
        const HitData *h = &d->hit_data.v[uniq.v[m]];
        static const int64_t wv[3] = {-1, 0, 5};
        for (int w = 0; w < 3; w++) {
            ConstMovePhysics ph;
            constants_compute_move_physics(h->damage, h->damage_type, h->atck_kind, h->damage_kind, h->vector, h->power,
                                           h->guard_time, h->shc, h->hit_flag, wv[w] >= 0, wv[w] >= 0 ? wv[w] : 0, &ph);
            sb_puts(o, "phys ");
            put_opt(o, wv[w] >= 0, wv[w]);
            sb_putc(o, ' ');
            dump_fd1_physics(o, &ph);
            sb_putc(o, '\n');
            constants_move_physics_free(&ph);
        }
    }
    VEC_FREE(&uniq);
}

static void fd1_source(StrBuf *o, const char *root, int64_t cid)
{
    static const char *const routines[] = {"assist", "unison", "zero", "atck"};
    char rel[40], *path, *src;
    StrMap fb;
    size_t it = 0;
    const char *k;
    SmapVal v;
    snprintf(rel, sizeof rel, "src/s_pl%02llx.c", (long long)cid);
    path = util_path_join(root, rel);
    src = util_file_exists(path) ? util_read_text(path) : NULL;
    free(path);
    if (!src) return;
    frame_data_function_bodies(src, &fb);
    while (smap_next(&fb, &it, &k, &v)) sb_printf(o, "fb %s %zu\n", k, strlen(v.p));
    frame_data_function_bodies_free(&fb);
    for (int r = 0; r < 4; r++) {
        char fname[48];
        size_t s0, s1;
        snprintf(fname, sizeof fname, "pl%02llx_sp_%s", (long long)cid, routines[r]);
        sb_printf(o, "span %s ", fname);
        if (frame_data_c_function_span(src, fname, &s0, &s1)) {
            char *body = util_xstrndup(src + s0, s1 - s0);
            FdPersonalSites ps = {0};
            sb_printf(o, "%zu %zu\n", s0, s1);
            frame_data_personal_sites(body, cid, &ps);
            for (size_t m = 0; m < ps.n; m++) {
                sb_printf(o, "ps %s ", routines[r]);
                dump_fd1_site(o, &ps.v[m]);
                sb_putc(o, '\n');
            }
            frame_data_personal_sites_free(&ps);
            free(body);
        } else {
            sb_puts(o, "None\n");
        }
    }
    free(src);
}

static void fd1_per_char(StrBuf *o, const char *root, int64_t cid, const FdPlDatCharData *d)
{
    FdI64Map dd = {0};
    FdAssists as = {0};
    FdTimers tm = {0};
    FdPersonalSites un = {0};
    StrList types = {0};
    StrMap mn;
    size_t it = 0;
    const char *k;
    SmapVal v;
    frame_data_damage_durations(d, &dd);
    sb_puts(o, "dd ");
    for (size_t i = 0; i < dd.n; i++) sb_printf(o, "%s%lld=%lld", i ? ";" : "", (long long)dd.ent[i].key, (long long)dd.ent[i].val);
    sb_putc(o, '\n');
    frame_data_map_free(&dd);
    for (int depth = 3; depth >= 0; depth -= 3) {
        FdNamedLists cd = {0};
        frame_data_code_defense(root, cid, depth, &cd);
        sb_printf(o, "cdef%d ", depth);
        for (size_t i = 0; i < cd.n; i++) {
            if (i) sb_putc(o, ';');
            put_esc(o, cd.v[i].name);
            sb_putc(o, '=');
            put_list(o, &cd.v[i].list);
        }
        sb_putc(o, '\n');
        frame_data_named_lists_free(&cd);
    }
    fd1_source(o, root, cid);
    frame_data_parse_assist_details(root, cid, &as);
    for (size_t i = 0; i < as.n; i++) {
        sb_printf(o, "assist %s ", as.v[i].slot);
        dump_fd1_assist(o, &as.v[i]);
        sb_putc(o, '\n');
    }
    for (size_t i = 0; i < as.n; i++) {
        sb_printf(o, "pa %s ", as.v[i].slot);
        put_esc(o, as.v[i].macro);
        sb_putc(o, '|');
        put_esc(o, as.v[i].name);
        sb_putc(o, '\n');
    }
    frame_data_assists_free(&as);
    frame_data_extract_timer_durations(root, cid, &tm);
    for (size_t i = 0; i < tm.n; i++) {
        sb_printf(o, "timer %s ", tm.v[i].macro);
        dump_fd1_timer(o, &tm.v[i]);
        sb_putc(o, '\n');
    }
    frame_data_timers_free(&tm);
    frame_data_move_names(root, cid, &mn);
    while (smap_next(&mn, &it, &k, &v)) {
        sb_printf(o, "mn %s=", k);
        put_esc(o, v.p);
        sb_putc(o, '\n');
    }
    it = 0;
    while (smap_next(&mn, &it, &k, &v)) {
        char *h = frame_data_humanize(k);
        sb_printf(o, "hum %s=", k);
        put_esc(o, h);
        sb_putc(o, '\n');
        free(h);
    }
    frame_data_move_names_free(&mn);
    frame_data_unison_entries(root, cid, &un);
    for (size_t i = 0; i < un.n; i++) {
        sb_printf(o, "un %lld ", (long long)un.v[i].slot);
        put_esc(o, un.v[i].macro);
        sb_putc(o, ' ');
        put_opt(o, un.v[i].has_level, un.v[i].level);
        sb_putc(o, '\n');
    }
    frame_data_personal_sites_free(&un);
    frame_data_assist_type_names(root, &types);
    sb_puts(o, "types ");
    put_list(o, &types);
    sb_printf(o, "\nsteps %zu ofs %zu\n", frame_data_assist_steps(root)->n, frame_data_assist_offsets(root)->n);
    strlist_free(&types);
}

static void dump_fd1_char(const char *root, int64_t cid, const FdI64Map *ref, const BounceVec *rules, StrBuf *o)
{
    FdPlDatCharData d;
    char *err = NULL;
    FdTiming *seq0s;
    size_t n_seq;
    FdStatus st = frame_data_load_char_binary(root, cid, NULL, &d, &err);
    if (st != FD_OK) util_die("load_char_binary %02llx: %s: %s", (long long)cid, frame_data_status_exc(st), err);
    sb_printf(o, "# frame_data fd1 dump of character %02llx\n", (long long)cid);
    fd1_anims(o, &d, &seq0s, &n_seq);
    fd1_advantages(o, &d, seq0s, n_seq, ref);
    fd1_hits(o, &d, cid, rules);
    fd1_per_char(o, root, cid, &d);
    for (size_t k = 0; k < n_seq; k++) frame_data_timing_free(&seq0s[k]);
    free(seq0s);
    frame_data_free(&d);
}

int dump_fd1(const char *root, const char *out_dir, const char *chars)
{
    char *dir = util_path_join(out_dir, "fd1"), *err = NULL;
    int rc = 0;
    StrList ids = {0};
    FdPlDatCharData d0;
    FdI64Map ref = {0};
    BounceVec rules = {0};
    FdStatus st;
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    st = frame_data_load_char_binary(root, 0, NULL, &d0, &err);
    if (st != FD_OK) util_die("load_char_binary 00: %s: %s", frame_data_status_exc(st), err);
    frame_data_damage_durations(&d0, &ref);
    frame_data_free(&d0);
    c_data_parse_bounce_rules(root, &rules);
    if (chars) {
        ids = util_py_split(chars, ",");
    } else {
        for (int c = 0; c < 0x3b; c++) {
            char b[8];
            snprintf(b, sizeof b, "%02x", c);
            strlist_push(&ids, b);
        }
    }
    for (size_t i = 0; i < ids.n; i++) {
        int64_t cid;
        char name[32];
        StrBuf o;
        if (!util_py_int(ids.v[i], 16, &cid)) util_die("bad character id %s", ids.v[i]);
        sb_init(&o);
        dump_fd1_char(root, cid, &ref, &rules, &o);
        snprintf(name, sizeof name, "char%02llx.txt", (long long)cid);
        if (!write_out(dir, name, &o)) rc = 1;
        sb_free(&o);
    }
    strlist_free(&ids);
    frame_data_map_free(&ref);
    VEC_FREE(&rules);
    free(dir);
    return rc;
}

/* ==== the fd4 section (Task FD4): compared with handoff/py/fd4_dump.py ====
 *
 * fd4/charXX.txt, for each character XX, from load_char_binary(root, XX), for each animation in the order of anims:
 *   == anim <g> <a> <n frames>
 *   mt1 <0|1> <timing>   compute_move_timing(data, [(g, a, False)], has_hit=0|1), no spawn and no flash
 *   mt3 <0|1> <timing>   the same on the previous two animations and this one, eff = g in EF_GROUPS (fd1's chain3)
 * A <timing> is fd1's. */

static void fd4_line(StrBuf *o, const char *tag, const FdPlDatCharData *d, const FdState *st, size_t n)
{
    for (int h = 0; h < 2; h++) {
        FdTiming t;
        frame_data_compute_move_timing(d, st, n, FRAME_DATA_HOLD_DUR, h, NULL, NULL, &t);
        sb_printf(o, "%s %d ", tag, h);
        dump_fd1_timing(o, &t);
        sb_putc(o, '\n');
        frame_data_timing_free(&t);
    }
}

int dump_fd4(const char *root, const char *out_dir, const char *chars)
{
    char *dir = util_path_join(out_dir, "fd4");
    int rc = 0;
    StrList ids = {0};
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    if (chars) {
        ids = util_py_split(chars, ",");
    } else {
        for (int c = 0; c < 0x3b; c++) {
            char b[8];
            snprintf(b, sizeof b, "%02x", c);
            strlist_push(&ids, b);
        }
    }
    for (size_t i = 0; i < ids.n; i++) {
        int64_t cid;
        char name[32], *err = NULL;
        StrBuf o;
        FdPlDatCharData d;
        FdStatus st;
        if (!util_py_int(ids.v[i], 16, &cid)) util_die("bad character id %s", ids.v[i]);
        st = frame_data_load_char_binary(root, cid, NULL, &d, &err);
        if (st != FD_OK) util_die("load_char_binary %02llx: %s: %s", (long long)cid, frame_data_status_exc(st), err);
        sb_init(&o);
        sb_printf(&o, "# frame_data fd4 dump of character %02llx\n", (long long)cid);
        for (size_t k = 0; k < d.anims.v.n; k++) {
            const FdAnim *an = &d.anims.v.v[k];
            FdState states[3];
            size_t ns = 0;
            sb_printf(&o, "== anim %lld %lld %zu\n", (long long)an->group, (long long)an->anim, an->frames.n);
            states[0].group = an->group;
            states[0].anim = an->anim;
            states[0].eff = false;
            fd4_line(&o, "mt1", &d, states, 1);
            for (size_t m = k >= 2 ? k - 2 : 0; m <= k; m++) {
                states[ns].group = d.anims.v.v[m].group;
                states[ns].anim = d.anims.v.v[m].anim;
                states[ns].eff = fd1_is_ef(d.anims.v.v[m].group);
                ns++;
            }
            fd4_line(&o, "mt3", &d, states, ns);
        }
        snprintf(name, sizeof name, "char%02llx.txt", (long long)cid);
        if (!write_out(dir, name, &o)) rc = 1;
        sb_free(&o);
        frame_data_free(&d);
    }
    strlist_free(&ids);
    free(dir);
    return rc;
}
