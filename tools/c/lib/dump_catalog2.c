/* dump_catalog2: the dump that checks the second half of move_catalog against move_catalog.py: build_catalog for every character,
 * once without overrides and once with the repo's override file and the editor's actions. `reader_dump --section catalog2` writes
 *
 *   catalog2/plain/charXX.txt   build_catalog(root, cid, use_overrides=False)
 *   catalog2/ovr/charXX.txt     build_catalog(root, cid, acts): the override file of tools/move_editor/move_overrides, and `acts`
 *                               as the editor builds them from load_character (group, anim_idx, seq_name, the sequence's comment)
 *
 * The Python side is the scratch script handoff/py/catalog2_dump.py. Lines (strings in the quoting of dump_walk_put_q):
 *   catalog char=XX moves=N overrides_used=T|F
 *   forms none | forms var=".." default=".." n=N, then ` form "id" value=n name=".." short=".." enter=".." setup=".."`
 *   hit_names n:"sym" ...   /   hit_notes n:"note" ...
 *   move key=".." name=".." command=".." kind=".." sp=[..] form=none|".." form_label=".." mark=T|F freeze=T|F, then
 *    version "key" "label" [l,p ...]
 *    state g a label=".." funcs=[..] versions=[..] hits={"v":[..] ...} effect=T|F tags=["k":v ...] custom=T|F stance=".." vc=T|F
 *    hit n versions=[..] label=".." sym=".." note=".." vcounter=T|F effect=T|F stance=".." vc=T|F
 *    timer func=".." line=n field=".." values={"v":n ...} text=".."
 *    note ".."   (one per note)
 *    alts [..]  /  seen [..]  /  r2 {"k":none|n ...}  /  vlevels {"k":n ...}
 *   raised Name: "message"      instead of the catalog, when build_catalog raises */
#include "dump_catalog2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "constants.h"
#include "dump_walk.h"

static void put_q(StrBuf *sb, const char *s)
{
    dump_walk_put_q(sb, s ? s : "");
}

static const char *tf(bool b)
{
    return b ? "T" : "F";
}

static void put_names(StrBuf *sb, const StrList *l)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, l->v[i]);
    }
    sb_putc(sb, ']');
}

static void put_ints(StrBuf *sb, const int64_t *v, size_t n)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < n; i++) sb_printf(sb, "%s%lld", i ? " " : "", (long long)v[i]);
    sb_putc(sb, ']');
}

static void put_kv_int(StrBuf *sb, const McKeyIntVec *d)
{
    sb_putc(sb, '{');
    for (size_t i = 0; i < d->n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, d->v[i].key);
        sb_printf(sb, ":%lld", (long long)d->v[i].val);
    }
    sb_putc(sb, '}');
}

void dump_catalog2_put_state(StrBuf *sb, const char *indent, const McState *s)
{
    sb_printf(sb, "%sstate %lld %lld label=", indent, (long long)s->group, (long long)s->anim);
    put_q(sb, s->label);
    sb_puts(sb, " funcs=");
    put_names(sb, &s->funcs);
    sb_puts(sb, " versions=");
    put_names(sb, &s->versions);
    sb_puts(sb, " hits={");
    for (size_t i = 0; i < s->hits.n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, s->hits.v[i].key);
        sb_putc(sb, ':');
        put_ints(sb, s->hits.v[i].ids.v, s->hits.v[i].ids.n);
    }
    sb_printf(sb, "} effect=%s tags=[", tf(s->effect));
    for (size_t i = 0; i < s->tags.n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, s->tags.v[i].name);
        sb_printf(sb, ":%lld", (long long)s->tags.v[i].value);
    }
    sb_printf(sb, "] custom=%s stance=", tf(s->custom_label));
    put_q(sb, s->stance);
    sb_printf(sb, " vc=%s\n", tf(s->vc_only));
}

void dump_catalog2_put_hit(StrBuf *sb, const char *indent, const McHit *h)
{
    sb_printf(sb, "%shit %lld versions=", indent, (long long)h->atck_no);
    put_names(sb, &h->versions);
    sb_puts(sb, " label=");
    put_q(sb, h->label);
    sb_puts(sb, " sym=");
    put_q(sb, h->sym);
    sb_puts(sb, " note=");
    put_q(sb, h->note);
    sb_printf(sb, " vcounter=%s effect=%s stance=", tf(h->variable_counter), tf(h->effect));
    put_q(sb, h->stance);
    sb_printf(sb, " vc=%s\n", tf(h->vc_only));
}

void dump_catalog2_put_move(StrBuf *sb, const McMove *m)
{
    sb_puts(sb, "move key=");
    put_q(sb, m->key);
    sb_puts(sb, " name=");
    put_q(sb, m->name);
    sb_puts(sb, " command=");
    put_q(sb, m->command);
    sb_puts(sb, " kind=");
    put_q(sb, m->kind);
    sb_puts(sb, " sp=");
    put_ints(sb, m->sp_types.v, m->sp_types.n);
    sb_puts(sb, " form=");
    if (m->form) put_q(sb, m->form);
    else sb_puts(sb, "none");
    sb_puts(sb, " form_label=");
    put_q(sb, m->form_label);
    sb_printf(sb, " mark=%s freeze=%s\n", tf(m->hit_from_mark), tf(m->super_freeze));
    for (size_t i = 0; i < m->versions.n; i++) {
        const McVersion *v = &m->versions.v[i];
        sb_puts(sb, " version ");
        put_q(sb, v->key);
        sb_putc(sb, ' ');
        put_q(sb, v->label);
        sb_puts(sb, " [");
        for (size_t k = 0; k < v->combos.n; k++) sb_printf(sb, "%s%d,%d", k ? " " : "", v->combos.v[k].level, v->combos.v[k].pk);
        sb_puts(sb, "]\n");
    }
    for (size_t i = 0; i < m->states.n; i++) dump_catalog2_put_state(sb, " ", m->states.v[i]);
    for (size_t i = 0; i < m->hits.n; i++) dump_catalog2_put_hit(sb, " ", m->hits.v[i]);
    for (size_t i = 0; i < m->timers.n; i++) {
        const McTimer *t = m->timers.v[i];
        sb_puts(sb, " timer func=");
        put_q(sb, t->func);
        sb_printf(sb, " line=%lld field=", (long long)t->line);
        put_q(sb, t->field_name);
        sb_puts(sb, " values=");
        put_kv_int(sb, &t->values);
        sb_puts(sb, " text=");
        put_q(sb, t->text);
        sb_putc(sb, '\n');
    }
    for (size_t i = 0; i < m->notes.n; i++) {
        sb_puts(sb, " note ");
        put_q(sb, m->notes.v[i]);
        sb_putc(sb, '\n');
    }
    sb_puts(sb, " alts ");
    put_names(sb, &m->alt_commands);
    sb_puts(sb, "\n seen ");
    put_names(sb, &m->funcs_seen);
    sb_puts(sb, "\n r2 {");
    for (size_t i = 0; i < m->start_routine_2.n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, m->start_routine_2.v[i].key);
        if (m->start_routine_2.v[i].has) sb_printf(sb, ":%lld", (long long)m->start_routine_2.v[i].val);
        else sb_puts(sb, ":none");
    }
    sb_puts(sb, "}\n vlevels ");
    put_kv_int(sb, &m->version_levels);
    sb_putc(sb, '\n');
}

void dump_catalog2_put_forms(StrBuf *sb, const McForms *f)
{
    if (!f) {
        sb_puts(sb, "forms none\n");
        return;
    }
    sb_puts(sb, "forms var=");
    put_q(sb, f->var);
    sb_puts(sb, " default=");
    put_q(sb, f->default_form);
    sb_printf(sb, " n=%zu\n", f->forms.n);
    for (size_t i = 0; i < f->forms.n; i++) {
        const McFormInfo *fi = &f->forms.v[i];
        sb_puts(sb, " form ");
        put_q(sb, fi->id);
        sb_printf(sb, " value=%lld name=", (long long)fi->value);
        put_q(sb, fi->name);
        sb_puts(sb, " short=");
        put_q(sb, fi->short_name);
        sb_puts(sb, " enter=");
        put_q(sb, fi->enter);
        sb_puts(sb, " setup=");
        put_q(sb, fi->enter_setup);
        sb_putc(sb, '\n');
    }
}

void dump_catalog2_put_catalog(StrBuf *sb, const McCatalog *c)
{
    sb_printf(sb, "catalog char=%02x moves=%zu overrides_used=%s\n", (unsigned)c->char_id, c->moves.n, tf(c->overrides_used));
    dump_catalog2_put_forms(sb, c->forms);
    /* "hit_names " and then the items joined by spaces, so an empty map keeps the space, as catalog2_fmt.py prints it */
    sb_puts(sb, "hit_names ");
    for (size_t i = 0; i < c->hit_names.n; i++) {
        sb_printf(sb, "%s%lld:", i ? " " : "", (long long)c->hit_names.v[i].key);
        put_q(sb, c->hit_names.v[i].val);
    }
    sb_puts(sb, "\nhit_notes ");
    for (size_t i = 0; i < c->hit_notes.n; i++) {
        sb_printf(sb, "%s%lld:", i ? " " : "", (long long)c->hit_notes.v[i].key);
        put_q(sb, c->hit_notes.v[i].val);
    }
    sb_putc(sb, '\n');
    for (size_t i = 0; i < c->moves.n; i++) dump_catalog2_put_move(sb, c->moves.v[i]);
}

/* ---- the dump ---- */

static IntVec parse_ids(const DumpOpts *opts)
{
    IntVec ids = {0};
    if (opts->chars) {
        StrList parts = util_py_split(opts->chars, ",");
        for (size_t i = 0; i < parts.n; i++) {
            int64_t v;
            if (!util_py_int(parts.v[i], 16, &v)) util_die("bad character id %s", parts.v[i]);
            VEC_PUSH(&ids, v);
        }
        strlist_free(&parts);
    } else {
        for (int64_t v = 0; v < 0x3B; v++) VEC_PUSH(&ids, v);
    }
    return ids;
}

static void write_one(const char *dir, int64_t cid, const McCatalog *cat, const char *err)
{
    char name[32], *path;
    StrBuf sb;
    sb_init(&sb);
    if (cat) {
        dump_catalog2_put_catalog(&sb, cat);
    } else {
        /* err is "Name: message" */
        const char *colon = strstr(err, ": ");
        sb_puts(&sb, "raised ");
        if (colon) {
            sb_putn(&sb, err, (size_t)(colon - err));
            sb_puts(&sb, ": ");
            put_q(&sb, colon + 2);
        } else {
            sb_puts(&sb, err);
            sb_puts(&sb, ": \"\"");
        }
        sb_putc(&sb, '\n');
    }
    snprintf(name, sizeof name, "char%02x.txt", (unsigned)cid);
    path = util_path_join(dir, name);
    if (!util_write_bytes(path, sb.s, sb.len)) util_die("cannot write %s", path);
    free(path);
    sb_free(&sb);
}

int dump_catalog2(const DumpOpts *opts)
{
    IntVec ids = parse_ids(opts);
    char *plain = util_path_join(opts->out_dir, "catalog2/plain");
    char *ovr = util_path_join(opts->out_dir, "catalog2/ovr");
    char *odir = move_catalog_override_dir(opts->root);
    if (!util_mkdirs(plain) || !util_mkdirs(ovr)) util_die("cannot create %s", ovr);
    for (size_t i = 0; i < ids.n; i++) {
        int cid = (int)ids.v[i];
        char *err = NULL;
        McCatalog *cat = move_catalog_build_catalog(opts->root, cid, NULL, false, NULL, odir, &err);
        CharSourceData cd;
        char *lerr = NULL;
        McActions acts = {0};
        write_one(plain, cid, cat, err);
        move_catalog_catalog_free(cat);
        free(err);
        err = NULL;
        if (!c_data_load_character(opts->root, cid, &cd, &lerr)) util_die("load_character(%02x): %s", (unsigned)cid, lerr ? lerr : "");
        for (size_t a = 0; a < cd.actions.n; a++) {
            McAction ma;
            SmapVal sv;
            ma.group = cd.actions.v[a].group;
            ma.anim = cd.actions.v[a].anim_idx;
            ma.seq_name = util_xstrdup(cd.actions.v[a].seq_name);
            ma.comment = util_xstrdup(smap_get(&cd.sequences, cd.actions.v[a].seq_name, &sv) ? (((const CharSequence *)sv.p)->comment ? ((const CharSequence *)sv.p)->comment : "") : "");
            VEC_PUSH(&acts, ma);
        }
        c_data_free(&cd);
        cat = move_catalog_build_catalog(opts->root, cid, &acts, true, NULL, odir, &err);
        write_one(ovr, cid, cat, err);
        move_catalog_catalog_free(cat);
        free(err);
        move_catalog_actions_free(&acts);
    }
    move_catalog_src_cache_clear();
    VEC_FREE(&ids);
    free(plain);
    free(ovr);
    free(odir);
    return 0;
}
