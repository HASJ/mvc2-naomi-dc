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
#include "frame_data.h"
#include "pl_dat.h"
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
