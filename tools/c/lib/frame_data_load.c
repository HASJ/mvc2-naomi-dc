/* frame_data_load: the loader half of tools/move_editor/frame_data.py (lines 63 to 530: PlDatCharData and the readers
 * up to frame_is_active). See frame_data.h. */
#include "frame_data.h"

#include <stdio.h>
#include <string.h>

#include "c_data.h"
#include "constants.h"
#include "pl_dat.h"
#include "util.h"

const int64_t frame_data_ef_groups[FRAME_DATA_N_EF_GROUPS] = {23, 27, 28};

bool frame_data_is_spr_char_id(int64_t char_id)
{
    return char_id == FRAME_DATA_CHAR_SENTINEL;
}

/* ---- FdI64Map ---- */

static uint32_t fd_hash(int64_t key)
{
    uint64_t x = (uint64_t)key;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return (uint32_t)x;
}

/* The slot of key, or of the empty slot where it would go. nslots is a power of two. */
static size_t fd_map_slot(const FdI64Map *m, int64_t key)
{
    size_t mask = m->nslots - 1, s = fd_hash(key) & mask;
    while (m->slots[s] && m->ent[m->slots[s] - 1].key != key) s = (s + 1) & mask;
    return s;
}

static void fd_map_rehash(FdI64Map *m, size_t nslots)
{
    free(m->slots);
    m->nslots = nslots;
    m->slots = util_xcalloc(nslots, sizeof *m->slots);
    for (size_t i = 0; i < m->n; i++) m->slots[fd_map_slot(m, m->ent[i].key)] = (uint32_t)(i + 1);
}

bool frame_data_map_get(const FdI64Map *m, int64_t key, int64_t *out)
{
    size_t s;
    if (!m->nslots) return false;
    s = fd_map_slot(m, key);
    if (!m->slots[s]) return false;
    if (out) *out = m->ent[m->slots[s] - 1].val;
    return true;
}

bool frame_data_map_has(const FdI64Map *m, int64_t key)
{
    return frame_data_map_get(m, key, NULL);
}

void frame_data_map_set(FdI64Map *m, int64_t key, int64_t val)
{
    size_t s;
    if (m->nslots == 0 || (m->n + 1) * 2 > m->nslots) fd_map_rehash(m, m->nslots ? m->nslots * 2 : 16);
    s = fd_map_slot(m, key);
    if (m->slots[s]) {
        m->ent[m->slots[s] - 1].val = val;
        return;
    }
    if (m->n >= UINT32_MAX - 1) util_die("FdI64Map: too many entries");
    if (m->n == m->cap) {
        m->cap = m->cap ? m->cap * 2 : 8;
        m->ent = util_xrealloc(m->ent, m->cap * sizeof *m->ent);
    }
    m->ent[m->n].key = key;
    m->ent[m->n].val = val;
    m->n++;
    m->slots[s] = (uint32_t)m->n;
}

void frame_data_map_free(FdI64Map *m)
{
    free(m->ent);
    free(m->slots);
    memset(m, 0, sizeof *m);
}

void frame_data_map_copy(FdI64Map *dst, const FdI64Map *src)
{
    memset(dst, 0, sizeof *dst);
    for (size_t i = 0; i < src->n; i++) frame_data_map_set(dst, src->ent[i].key, src->ent[i].val);
}

int64_t frame_data_ga_key(int64_t group, int64_t anim)
{
    if (group < 0 || group > INT32_MAX || anim < 0 || anim > INT32_MAX)
        util_die("frame_data: a (group, anim) key out of range: (%lld, %lld)", (long long)group, (long long)anim);
    return (int64_t)(((uint64_t)group << 32) | (uint64_t)anim);
}

int64_t frame_data_ga_group(int64_t key)
{
    return (int64_t)((uint64_t)key >> 32);
}

int64_t frame_data_ga_anim(int64_t key)
{
    return (int64_t)((uint64_t)key & 0xffffffffULL);
}

/* ---- the containers ---- */

const IntVec *frame_data_group_table(const FdGroupTables *gt, int64_t group)
{
    int64_t pos;
    if (!frame_data_map_get(&gt->index, group, &pos)) return NULL;
    return &gt->lists.v[gt->groups.v[pos].list];
}

void frame_data_group_tables_free(FdGroupTables *gt)
{
    for (size_t i = 0; i < gt->lists.n; i++) VEC_FREE(&gt->lists.v[i]);
    VEC_FREE(&gt->lists);
    VEC_FREE(&gt->groups);
    frame_data_map_free(&gt->index);
}

/* Add group g with a new list (a copy of n values) or, when list_idx is not SIZE_MAX, with an existing list. */
static void fd_gt_add(FdGroupTables *gt, int64_t g, size_t list_idx)
{
    FdGroup e;
    int64_t pos;
    e.group = g;
    e.list = list_idx;
    if (frame_data_map_get(&gt->index, g, &pos)) {
        gt->groups.v[pos].list = list_idx;
        return;
    }
    VEC_PUSH(&gt->groups, e);
    frame_data_map_set(&gt->index, g, (int64_t)gt->groups.n - 1);
}

const FdAnim *frame_data_anims_get(const FdAnims *a, int64_t group, int64_t anim)
{
    int64_t pos;
    if (group < 0 || anim < 0 || group > INT32_MAX || anim > INT32_MAX) return NULL;
    if (!frame_data_map_get(&a->index, frame_data_ga_key(group, anim), &pos)) return NULL;
    return &a->v.v[pos];
}

/* anims[(g, a)] = a copy of n frames (an existing key keeps its place). */
static void fd_anims_set(FdAnims *an, int64_t g, int64_t a, const CGFrame *frames, size_t n)
{
    int64_t key = frame_data_ga_key(g, a), pos;
    FdFrames copy = {0};
    for (size_t i = 0; i < n; i++) VEC_PUSH(&copy, frames[i]);
    if (frame_data_map_get(&an->index, key, &pos)) {
        VEC_FREE(&an->v.v[pos].frames);
        an->v.v[pos].frames = copy;
        return;
    }
    {
        FdAnim e;
        e.group = g;
        e.anim = a;
        e.frames = copy;
        VEC_PUSH(&an->v, e);
    }
    frame_data_map_set(&an->index, key, (int64_t)an->v.n - 1);
}

void frame_data_anims_free(FdAnims *a)
{
    for (size_t i = 0; i < a->v.n; i++) VEC_FREE(&a->v.v[i].frames);
    VEC_FREE(&a->v);
    frame_data_map_free(&a->index);
}

void frame_data_flat_rows_free(FdFlatRows *f)
{
    VEC_FREE(&f->rows);
    frame_data_map_free(&f->start);
    frame_data_map_free(&f->loop);
}

void frame_data_hit_data_free(HitDataVec *v)
{
    for (size_t i = 0; i < v->n; i++) free(v->v[i].comment);
    VEC_FREE(v);
}

void frame_data_free(FdPlDatCharData *d)
{
    VEC_FREE(&d->spr_prm);
    VEC_FREE(&d->char_tbl);
    frame_data_group_tables_free(&d->group_tables);
    frame_data_anims_free(&d->anims);
    VEC_FREE(&d->frame_boxes);
    VEC_FREE(&d->hit_boxes);
    frame_data_hit_data_free(&d->hit_data);
    free(d->path);
    VEC_FREE(&d->rows);
    frame_data_map_free(&d->start);
    frame_data_map_free(&d->loop);
    frame_data_map_free(&d->omega_short_box);
    free(d->image);
    memset(d, 0, sizeof *d);
}

void frame_data_char_part_free(FdCharPart *p)
{
    VEC_FREE(&p->spr_prm);
    VEC_FREE(&p->char_tbl);
    frame_data_group_tables_free(&p->group_tables);
    frame_data_anims_free(&p->anims);
}

/* ---- the methods ---- */

const FdFrames *frame_data_frames(const FdPlDatCharData *d, int64_t group, int64_t anim)
{
    static const FdFrames empty = {0};
    const FdAnim *a = frame_data_anims_get(&d->anims, group, anim);
    return a ? &a->frames : &empty;
}

bool frame_data_has_anim(const FdPlDatCharData *d, int64_t group, int64_t anim)
{
    return frame_data_anims_get(&d->anims, group, anim) != NULL;
}

FrameBox frame_data_frame_box(const FdPlDatCharData *d, int64_t idx)
{
    FrameBox z;
    if (idx >= 0 && (uint64_t)idx < d->frame_boxes.n) return d->frame_boxes.v[idx];
    memset(&z, 0, sizeof z);
    return z;
}

const HitData *frame_data_hit(const FdPlDatCharData *d, int64_t atck_no)
{
    if (atck_no >= 0 && (uint64_t)atck_no < d->hit_data.n) return &d->hit_data.v[atck_no];
    return NULL;
}

int64_t frame_data_anim_count(const FdPlDatCharData *d, int64_t group)
{
    const IntVec *t = frame_data_group_table(&d->group_tables, group);
    return t ? (int64_t)t->n : 0;
}

/* ---- the binary reader ---- */

static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t rd_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

/* struct.unpack_from would raise struct.error past the end. */
static void fd_need(size_t len, int64_t pos, int64_t n, const char *what)
{
    if (pos < 0 || (uint64_t)pos + (uint64_t)n > len)
        util_die("struct.error: %s needs %lld bytes at %lld of a buffer of %zu", what, (long long)n, (long long)pos, len);
}

static int64_t u32_at(const uint8_t *buf, size_t len, int64_t pos)
{
    fd_need(len, pos, 4, "<I");
    return (int64_t)rd_u32(buf + pos);
}

CGFrame frame_data_parse_cg_frame(const uint8_t *buf, size_t len, int64_t pos)
{
    CGFrame f;
    const uint8_t *p;
    fd_need(len, pos, FRAME_DATA_CG_FRAME_SIZE, "<BBBBiBBBBBBBBHH");
    p = buf + pos;
    memset(&f, 0, sizeof f);
    f.prm = p[0];
    f.ftype = p[1];
    f.ctr = p[2];
    f.end = p[3];
    f.spr = (int64_t)(int32_t)rd_u32(p + 4);
    f.prio = p[8];
    f.shadow = p[9];
    f.atck = p[10];
    f.flag1 = p[11];
    f.se = p[12];
    f.zoom = p[13];
    f.unk = p[14];
    f.flag2 = p[15];
    f.rival = rd_u16(p + 16);
    f.box = rd_u16(p + 18);
    f.is_ef = false;
    return f;
}

CGFrame frame_data_parse_ef_frame(const uint8_t *buf, size_t len, int64_t pos)
{
    CGFrame f;
    const uint8_t *p;
    fd_need(len, pos, FRAME_DATA_EF_FRAME_SIZE, "<BBBBi");
    p = buf + pos;
    memset(&f, 0, sizeof f);
    f.prm = p[0];
    f.ftype = p[1];
    f.ctr = p[2];
    f.end = p[3];
    f.spr = (int64_t)(int32_t)rd_u32(p + 4);
    f.is_ef = true;
    return f;
}

bool frame_data_read_frames(const uint8_t *buf, size_t len, int64_t off, int64_t size, int64_t limit, FdFrames *frames,
                            int64_t *end, bool *ended)
{
    int64_t pos = off;
    bool cg = size == FRAME_DATA_CG_FRAME_SIZE;
    frames->n = 0;
    while (pos + size <= (int64_t)len && frames->n < FRAME_DATA_MAX_FRAMES) {
        CGFrame fr;
        if (limit >= 0 && frames->n && pos >= limit) {
            *end = pos;
            *ended = false;
            return true;
        }
        fr = cg ? frame_data_parse_cg_frame(buf, len, pos) : frame_data_parse_ef_frame(buf, len, pos);
        VEC_PUSH(frames, fr);
        pos += size;
        if (fr.end & 0x80) {
            *end = pos;
            *ended = true;
            return true;
        }
    }
    return false;
}

void frame_data_read_char_tbl(const uint8_t *buf, size_t len, int64_t spr_end, IntVec *out)
{
    int64_t lo = (int64_t)len, pos = spr_end;
    out->n = 0;
    while (pos + 4 <= (int64_t)len && pos < lo && out->n < 64) {
        int64_t v = u32_at(buf, len, pos);
        VEC_PUSH(out, v);
        if (pos + 4 <= v && v < lo) lo = v;
        pos += 4;
    }
}

static int cmp_i64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return x < y ? -1 : x > y;
}

/* sorted(set(v)): sorts in place and drops repeats; returns the new count. */
static size_t sort_unique(int64_t *v, size_t n)
{
    size_t k = 0;
    if (!n) return 0;
    qsort(v, n, sizeof *v, cmp_i64);
    for (size_t i = 1; i < n; i++)
        if (v[i] != v[k]) v[++k] = v[i];
    return k + 1;
}

void frame_data_read_group_tables(const uint8_t *buf, size_t len, const int64_t *char_tbl, size_t n_char_tbl,
                                  FdGroupTables *out)
{
    int64_t *offsets = util_xmalloc((n_char_tbl ? n_char_tbl : 1) * sizeof *offsets);
    size_t n_off = 0;
    int64_t lo_seq = (int64_t)len;
    FdI64Map by_off = {0}; /* offset -> list index */
    memset(out, 0, sizeof *out);
    for (size_t i = 0; i < n_char_tbl; i++)
        if (0 < char_tbl[i] && char_tbl[i] < (int64_t)len) offsets[n_off++] = char_tbl[i];
    n_off = sort_unique(offsets, n_off);
    for (size_t i = 0; i < n_off; i++) {
        int64_t off = offsets[i], nxt = i + 1 < n_off ? offsets[i + 1] : (int64_t)len, pos = off;
        IntVec entries = {0};
        while (pos + 4 <= (int64_t)len && pos < (nxt < lo_seq ? nxt : lo_seq)) {
            int64_t v = u32_at(buf, len, pos);
            VEC_PUSH(&entries, v);
            if (pos + 4 <= v && v < lo_seq && v > off) lo_seq = v;
            pos += 4;
        }
        VEC_PUSH(&out->lists, entries);
        frame_data_map_set(&by_off, off, (int64_t)out->lists.n - 1);
    }
    for (size_t g = 0; g < n_char_tbl; g++) {
        int64_t li;
        if (frame_data_map_get(&by_off, char_tbl[g], &li)) fd_gt_add(out, (int64_t)g, (size_t)li);
    }
    frame_data_map_free(&by_off);
    free(offsets);
}

bool frame_data_is_alias_group(const FdGroupTables *gt, int64_t g)
{
    int64_t pos;
    size_t list;
    if (!frame_data_map_get(&gt->index, g, &pos)) util_die("KeyError: %lld (_is_alias_group)", (long long)g);
    if (g < FRAME_DATA_FIRST_EXTRA_GROUP) return false;
    list = gt->groups.v[pos].list;
    for (int64_t h = 0; h < g; h++) {
        int64_t hp;
        if (frame_data_map_get(&gt->index, h, &hp) && gt->groups.v[hp].list == list) return true;
    }
    return false;
}

static bool fd_is_ef_group(int64_t g)
{
    for (int i = 0; i < FRAME_DATA_N_EF_GROUPS; i++)
        if (frame_data_ef_groups[i] == g) return true;
    return false;
}

/* residual() of read_char_part: false is None. */
static bool fd_residual(bool got, int64_t end, bool ended, int64_t limit, int64_t *gap)
{
    if (!got || !ended || end > limit) return false;
    *gap = limit - end;
    return util_py_mod(*gap, 4) == 0;
}

static bool fd_runs_into_next(bool got, int64_t end, bool ended, int64_t limit)
{
    return got && !ended && end == limit;
}

void frame_data_read_char_part(const uint8_t *buf, size_t len, int64_t char_id, FdCharPart *out)
{
    int64_t rows = frame_data_is_spr_char_id(char_id) ? FRAME_DATA_SPR_PRM_ROWS_SENTINEL : FRAME_DATA_SPR_PRM_ROWS;
    int64_t spr_end = rows * FRAME_DATA_SPR_PRM_ROW_BYTES;
    FdI64Map users = {0}; /* offset -> 1 | 2 when an EF group uses it */
    int64_t *seq = NULL;
    size_t n_seq;
    VEC(FdFrames) parsed = {0};
    FdI64Map parsed_at = {0}; /* offset -> index into parsed */
    FdFrames cg = {0}, ef = {0};
    memset(out, 0, sizeof *out);
    for (int64_t i = 0; i < rows; i++) {
        if ((i + 1) * 16 <= (int64_t)len) {
            SprPrm r;
            fd_need(len, i * FRAME_DATA_SPR_PRM_ROW_BYTES, 16, "<8H");
            for (int k = 0; k < 8; k++) r.row[k] = rd_u16(buf + i * FRAME_DATA_SPR_PRM_ROW_BYTES + 2 * k);
            VEC_PUSH(&out->spr_prm, r);
        }
    }
    frame_data_read_char_tbl(buf, len, spr_end, &out->char_tbl);
    frame_data_read_group_tables(buf, len, out->char_tbl.v, out->char_tbl.n, &out->group_tables);

    for (size_t gi = 0; gi < out->group_tables.groups.n; gi++) {
        int64_t g = out->group_tables.groups.v[gi].group;
        const IntVec *entries = &out->group_tables.lists.v[out->group_tables.groups.v[gi].list];
        if (frame_data_is_alias_group(&out->group_tables, g)) continue;
        for (size_t k = 0; k < entries->n; k++) {
            int64_t v = entries->v[k], flag = 0;
            if (!(0 < v && v < (int64_t)len)) continue;
            frame_data_map_get(&users, v, &flag);
            frame_data_map_set(&users, v, flag | 1 | (fd_is_ef_group(g) ? 2 : 0));
        }
    }
    seq = util_xmalloc((users.n ? users.n : 1) * sizeof *seq);
    for (size_t i = 0; i < users.n; i++) seq[i] = users.ent[i].key;
    n_seq = sort_unique(seq, users.n);

    for (size_t i = 0; i < n_seq; i++) {
        int64_t off = seq[i], limit = i + 1 < n_seq ? seq[i + 1] : (int64_t)len, flag = 0;
        int64_t cg_end = 0, ef_end = 0;
        bool cg_ended = false, ef_ended = false;
        bool cg_got = frame_data_read_frames(buf, len, off, FRAME_DATA_CG_FRAME_SIZE, limit, &cg, &cg_end, &cg_ended);
        int pick = cg_got ? 1 : 0; /* 0: None, 1: cg, 2: ef */
        FdFrames keep = {0};
        frame_data_map_get(&users, off, &flag);
        if (flag & 2) {
            bool ef_got = frame_data_read_frames(buf, len, off, FRAME_DATA_EF_FRAME_SIZE, limit, &ef, &ef_end, &ef_ended);
            int64_t r_cg = 0, r_ef = 0;
            bool has_cg = fd_residual(cg_got, cg_end, cg_ended, limit, &r_cg);
            bool has_ef = fd_residual(ef_got, ef_end, ef_ended, limit, &r_ef);
            if (has_cg && (!has_ef || r_cg <= r_ef)) pick = 1;
            else if (has_ef) pick = 2;
            else if (fd_runs_into_next(ef_got, ef_end, ef_ended, limit) && !fd_runs_into_next(cg_got, cg_end, cg_ended, limit))
                pick = 2;
            else pick = cg_got ? 1 : ef_got ? 2 : 0;
        }
        if (pick) {
            const FdFrames *src = pick == 1 ? &cg : &ef;
            for (size_t k = 0; k < src->n; k++) VEC_PUSH(&keep, src->v[k]);
        }
        VEC_PUSH(&parsed, keep);
        frame_data_map_set(&parsed_at, off, (int64_t)parsed.n - 1);
    }

    for (size_t gi = 0; gi < out->group_tables.groups.n; gi++) {
        int64_t g = out->group_tables.groups.v[gi].group;
        const IntVec *entries = &out->group_tables.lists.v[out->group_tables.groups.v[gi].list];
        if (g >= FRAME_DATA_ANIM_GROUPS || frame_data_is_alias_group(&out->group_tables, g)) continue;
        for (size_t a = 0; a < entries->n; a++) {
            int64_t pi;
            if (frame_data_map_get(&parsed_at, entries->v[a], &pi) && parsed.v[pi].n)
                fd_anims_set(&out->anims, g, (int64_t)a, parsed.v[pi].v, parsed.v[pi].n);
        }
    }

    for (size_t i = 0; i < parsed.n; i++) VEC_FREE(&parsed.v[i]);
    VEC_FREE(&parsed);
    VEC_FREE(&cg);
    VEC_FREE(&ef);
    frame_data_map_free(&parsed_at);
    frame_data_map_free(&users);
    free(seq);
}

/* ---- the flat rows ---- */

/* One chunk of _flat_rows: the rows up to END and the key the END row goes on from (has_tgt false is None). */
typedef struct {
    int64_t key;
    FdFrames frs;
    bool has_tgt;
    int64_t tgt;
} FdChunk;

typedef VEC(FdChunk) FdChunkVec;

/* A (group, anim) -> key entry of `starts`; has_key false is a key that is in no chunk's key space (never in base). */
typedef struct {
    int64_t ga;
    bool has_key;
    int64_t key;
} FdStart;

typedef VEC(FdStart) FdStartVec;

static int cmp_chunk(const void *a, const void *b)
{
    const FdChunk *x = a, *y = b;
    return x->key < y->key ? -1 : x->key > y->key;
}

/* _flat_rows(chunks, sorted(chunks), starts): the chunks are sorted here by key (both callers sort by a unique int:
 * the offset, or the sequence's position in decl_order). */
static void fd_flat_rows(FdChunkVec *chunks, const FdStartVec *starts, FdFlatRows *out)
{
    FdI64Map base = {0};
    memset(out, 0, sizeof *out);
    if (chunks->n) qsort(chunks->v, chunks->n, sizeof *chunks->v, cmp_chunk);
    for (size_t i = 0; i < chunks->n; i++) {
        frame_data_map_set(&base, chunks->v[i].key, (int64_t)out->rows.n);
        for (size_t k = 0; k < chunks->v[i].frs.n; k++) VEC_PUSH(&out->rows, chunks->v[i].frs.v[k]);
    }
    for (size_t i = 0; i < chunks->n; i++) {
        const FdChunk *c = &chunks->v[i];
        if (c->frs.n && (c->frs.v[c->frs.n - 1].end & 0x80)) {
            int64_t b = 0, t = -1;
            frame_data_map_get(&base, c->key, &b);
            if (c->has_tgt) frame_data_map_get(&base, c->tgt, &t);
            frame_data_map_set(&out->loop, b + (int64_t)c->frs.n - 1, t);
        }
    }
    for (size_t i = 0; i < starts->n; i++) {
        int64_t b;
        if (starts->v[i].has_key && frame_data_map_get(&base, starts->v[i].key, &b)) frame_data_map_set(&out->start, starts->v[i].ga, b);
    }
    frame_data_map_free(&base);
}

static void fd_chunks_free(FdChunkVec *c)
{
    for (size_t i = 0; i < c->n; i++) VEC_FREE(&c->v[i].frs);
    VEC_FREE(c);
}

/* starts[(g, a)] = key, as a dict assignment (an existing key keeps its place). */
static void fd_starts_set(FdStartVec *s, int64_t ga, bool has_key, int64_t key)
{
    FdStart e;
    for (size_t i = 0; i < s->n; i++)
        if (s->v[i].ga == ga) {
            s->v[i].has_key = has_key;
            s->v[i].key = key;
            return;
        }
    e.ga = ga;
    e.has_key = has_key;
    e.key = key;
    VEC_PUSH(s, e);
}

void frame_data_read_flat_rows_binary(const uint8_t *buf, size_t len, const FdGroupTables *gt, const FdAnims *anims,
                                      FdFlatRows *out)
{
    FdI64Map size_of = {0};
    FdStartVec starts = {0};
    FdChunkVec chunks = {0};
    FdI64Map chunk_at = {0}; /* offset -> index into chunks */
    IntVec queue = {0};
    FdFrames frs = {0};
    for (size_t i = 0; i < anims->v.n; i++) {
        const FdAnim *an = &anims->v.v[i];
        const IntVec *t = frame_data_group_table(gt, an->group);
        int64_t off;
        if (!t) util_die("KeyError: %lld (read_flat_rows_binary group_tables)", (long long)an->group);
        if (an->anim < 0 || (uint64_t)an->anim >= t->n)
            util_die("IndexError: list index out of range (read_flat_rows_binary group %lld anim %lld)", (long long)an->group,
                     (long long)an->anim);
        off = t->v[an->anim];
        if (!frame_data_map_has(&size_of, off))
            frame_data_map_set(&size_of, off,
                               an->frames.n && an->frames.v[0].is_ef ? FRAME_DATA_EF_FRAME_SIZE : FRAME_DATA_CG_FRAME_SIZE);
        fd_starts_set(&starts, frame_data_ga_key(an->group, an->anim), true, off);
    }
    for (size_t i = 0; i < size_of.n; i++) VEC_PUSH(&queue, size_of.ent[i].key);
    if (queue.n) qsort(queue.v, queue.n, sizeof *queue.v, cmp_i64);
    while (queue.n) {
        int64_t off = queue.v[--queue.n], size = 0, pos = 0;
        bool ended = false, has_tgt = false;
        int64_t tgt = 0;
        FdChunk c;
        if (frame_data_map_has(&chunk_at, off)) continue;
        frame_data_map_get(&size_of, off, &size);
        if (!frame_data_read_frames(buf, len, off, size, -1, &frs, &pos, &ended)) continue;
        if (ended && pos + 4 <= (int64_t)len) {
            int64_t v = u32_at(buf, len, pos);
            if (0 < v && v < (int64_t)len) {
                has_tgt = true;
                tgt = v;
                if (!frame_data_map_has(&size_of, v)) frame_data_map_set(&size_of, v, size);
                if (!frame_data_map_has(&chunk_at, v)) VEC_PUSH(&queue, v);
            }
        }
        c.key = off;
        c.has_tgt = has_tgt;
        c.tgt = tgt;
        memset(&c.frs, 0, sizeof c.frs);
        for (size_t k = 0; k < frs.n; k++) VEC_PUSH(&c.frs, frs.v[k]);
        VEC_PUSH(&chunks, c);
        frame_data_map_set(&chunk_at, off, (int64_t)chunks.n - 1);
    }
    fd_flat_rows(&chunks, &starts, out);
    fd_chunks_free(&chunks);
    frame_data_map_free(&chunk_at);
    frame_data_map_free(&size_of);
    VEC_FREE(&starts);
    VEC_FREE(&queue);
    VEC_FREE(&frs);
}

static CharSequence *fd_seq(const CharSourceData *cd, const char *name)
{
    SmapVal v;
    if (!smap_get(&cd->sequences, name, &v)) return NULL;
    return v.p;
}

static const StrList *fd_src_table(const CharSourceData *cd, const char *name)
{
    SmapVal v;
    if (!smap_get(&cd->group_tables, name, &v)) return NULL;
    return v.p;
}

/* build() of read_flat_rows_source: the rows from sequence position i on; *tgt_pos is -1 for None. */
static void fd_src_build(const CharSourceData *cd, const StrMap *pos_of, int64_t i, FdFrames *out, int64_t *tgt_pos)
{
    out->n = 0;
    *tgt_pos = -1;
    for (;;) {
        const char *name = cd->decl_order.v[i].name;
        const CharSequence *s = fd_seq(cd, name);
        if (!s) util_die("KeyError: '%s' (read_flat_rows_source sequences)", name);
        for (size_t k = 0; k < s->items.n; k++) {
            const SeqItem *it = &s->items.v[k];
            if (it->kind != SEQ_ITEM_FRAME) continue;
            VEC_PUSH(out, it->frame);
            if (it->frame.end & 0x80) {
                if (k + 1 < s->items.n && s->items.v[k + 1].kind == SEQ_ITEM_NEXT) {
                    SmapVal p;
                    if (smap_get(pos_of, s->items.v[k + 1].target, &p)) *tgt_pos = p.i;
                }
                return;
            }
        }
        i++;
        if (i >= (int64_t)cd->decl_order.n || cd->decl_order.v[i].is_tbl || !fd_seq(cd, cd->decl_order.v[i].name)) return;
    }
}

void frame_data_read_flat_rows_source(const CharSourceData *cd, const FdAnims *anims, FdFlatRows *out)
{
    StrMap pos_of;
    FdStartVec starts = {0};
    FdChunkVec chunks = {0};
    FdI64Map chunk_at = {0};
    IntVec queue = {0};
    FdFrames frs = {0};
    smap_init(&pos_of);
    for (size_t i = 0; i < cd->decl_order.n; i++)
        if (!cd->decl_order.v[i].is_tbl) smap_set(&pos_of, cd->decl_order.v[i].name, smap_val_i((int64_t)i));
    for (size_t i = 0; i < anims->v.n; i++) {
        int64_t g = anims->v.v[i].group, a = anims->v.v[i].anim;
        const StrList *t;
        const char *sym;
        SmapVal p;
        if (g < 0 || (uint64_t)g >= cd->char_tbl.n) util_die("IndexError: list index out of range (char_tbl[%lld])", (long long)g);
        t = fd_src_table(cd, cd->char_tbl.v[g]);
        if (!t) util_die("KeyError: '%s' (read_flat_rows_source group_tables)", cd->char_tbl.v[g]);
        if (a < 0 || (uint64_t)a >= t->n) util_die("IndexError: list index out of range (%s[%lld])", cd->char_tbl.v[g], (long long)a);
        sym = t->v[a];
        if (smap_get(&pos_of, sym, &p)) {
            fd_starts_set(&starts, frame_data_ga_key(g, a), true, p.i);
            VEC_PUSH(&queue, p.i);
        } else {
            fd_starts_set(&starts, frame_data_ga_key(g, a), false, 0);
        }
    }
    /* sorted({...}, key=pos_of.get, reverse=True), popped from the end: the lowest position first */
    queue.n = sort_unique(queue.v, queue.n);
    for (size_t i = 0; i < queue.n / 2; i++) {
        int64_t t = queue.v[i];
        queue.v[i] = queue.v[queue.n - 1 - i];
        queue.v[queue.n - 1 - i] = t;
    }
    while (queue.n) {
        int64_t pos = queue.v[--queue.n], tgt = -1;
        FdChunk c;
        if (frame_data_map_has(&chunk_at, pos)) continue;
        fd_src_build(cd, &pos_of, pos, &frs, &tgt);
        c.key = pos;
        c.has_tgt = tgt >= 0;
        c.tgt = tgt;
        memset(&c.frs, 0, sizeof c.frs);
        for (size_t k = 0; k < frs.n; k++) VEC_PUSH(&c.frs, frs.v[k]);
        VEC_PUSH(&chunks, c);
        frame_data_map_set(&chunk_at, pos, (int64_t)chunks.n - 1);
        if (tgt >= 0 && !frame_data_map_has(&chunk_at, tgt)) VEC_PUSH(&queue, tgt);
    }
    fd_flat_rows(&chunks, &starts, out);
    fd_chunks_free(&chunks);
    frame_data_map_free(&chunk_at);
    smap_free(&pos_of);
    VEC_FREE(&starts);
    VEC_FREE(&queue);
    VEC_FREE(&frs);
}

void frame_data_read_frame_boxes(const uint8_t *buf, size_t len, FrameBoxVec *out)
{
    size_t n = len / 16;
    out->n = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *p = buf + i * 16;
        FrameBox b;
        b.atck_box = rd_u16(p);
        b.atck_box2 = rd_u16(p + 2);
        b.body_box0 = rd_u16(p + 4);
        b.body_box1 = rd_u16(p + 6);
        b.body_box2 = rd_u16(p + 8);
        b.body_box3 = rd_u16(p + 10);
        b.catch_box = rd_u16(p + 12);
        b.catch_box2 = rd_u16(p + 14);
        VEC_PUSH(out, b);
    }
}

void frame_data_read_hit_data(const uint8_t *buf, size_t len, HitDataVec *out)
{
    size_t n = len / 28;
    for (size_t i = 0; i < out->n; i++) free(out->v[i].comment);
    out->n = 0;
    for (size_t i = 0; i < n; i++) {
        HitData h;
        memset(&h, 0, sizeof h);
        for (int k = 0; k < C_DATA_HIT_DATA_FIELDS; k++) h.v[k] = buf[i * 28 + k];
        h.vector = c_data_to_s8(h.vector);
        h.comment = util_xstrdup("");
        VEC_PUSH(out, h);
    }
}

/* ---- loading ---- */

const char *frame_data_status_exc(FdStatus st)
{
    switch (st) {
    case FD_OK: return "ok";
    case FD_ERR_NOT_FOUND: return "FileNotFoundError";
    case FD_ERR_VALUE: return "ValueError";
    case FD_ERR_OS: return "OSError";
    }
    return "?";
}

char *frame_data_default_disc_dir(const char *repo_root)
{
    char *a = util_path_join(repo_root, "ports"), *b = util_path_join(a, "build-dist"), *c = util_path_join(b, "disc");
    free(a);
    free(b);
    return c;
}

char *frame_data_pl_dat_path(int64_t char_id, const char *disc_dir)
{
    char name[64];
    if (char_id < 0) snprintf(name, sizeof name, "PL-%llX_DAT.BIN", (unsigned long long)(0 - (uint64_t)char_id));
    else snprintf(name, sizeof name, "PL%02llX_DAT.BIN", (unsigned long long)char_id);
    return util_path_join(disc_dir, name);
}

static void fd_copy_boxes(FrameBoxVec *dst, const FrameBoxVec *src)
{
    memset(dst, 0, sizeof *dst);
    for (size_t i = 0; i < src->n; i++) VEC_PUSH(dst, src->v[i]);
}

static void fd_copy_hits(HitDataVec *dst, const HitDataVec *src)
{
    memset(dst, 0, sizeof *dst);
    for (size_t i = 0; i < src->n; i++) {
        HitData h = src->v[i];
        h.comment = util_xstrdup(src->v[i].comment ? src->v[i].comment : "");
        VEC_PUSH(dst, h);
    }
}

/* shl30_03.c:150 really reads ew (the head), not nw (the newly
 * allocated part). Its cg_adrs points at a short EF_CHAR_DATA frame.
 * CHAR_DATA::frame_box_no is the little-endian word at byte 18; that
 * can lie beyond the short record. Resolve only the exact head rows
 * using the packed character image, including CG_NEXT relocation words.
 * Never reinterpret host structs or read beyond the image. */
static void fd_omega_short_boxes(FdPlDatCharData *d, const uint8_t *buf, size_t len, int64_t table)
{
    if (d->char_id != 0x30 || !buf || table <= 0 || (uint64_t)table >= len || len-(size_t)table < 40) return;
    for (int64_t a = 7; a <= 9; a++) {
        int64_t start, at = u32_at(buf, len, table + a*4);
        if (at <= 0 || !frame_data_map_get(&d->start, frame_data_ga_key(27,a), &start)) continue;
        for (int64_t i = 0; i < 2; i++) {
            int64_t row = start+i, off = at+i*8;
            if (row < 0 || (uint64_t)row >= d->rows.n || !d->rows.v[row].is_ef ||
                off < 0 || (uint64_t)off >= len || len-(size_t)off < 20) continue;
            const CGFrame *f = &d->rows.v[row];
            if (f->ctr != buf[off+2] || f->end != buf[off+3] ||
                (uint32_t)f->spr != (uint32_t)u32_at(buf,len,off+4)) continue;
            int64_t box = buf[off+18] | ((int64_t)buf[off+19] << 8);
            if ((uint64_t)box < d->frame_boxes.n) frame_data_map_set(&d->omega_short_box,row,box);
        }
    }
}

void frame_data_from_char_data(int64_t char_id, const CharSourceData *cd, FdPlDatCharData *out)
{
    StrMap seq_pos, referenced;
    StrList seq_order = {0};
    FdFrames run = {0};
    FdFlatRows flat;
    memset(out, 0, sizeof *out);
    smap_init(&seq_pos);
    smap_init(&referenced);
    for (size_t i = 0; i < cd->decl_order.n; i++)
        if (!cd->decl_order.v[i].is_tbl) {
            strlist_push(&seq_order, cd->decl_order.v[i].name);
            smap_set(&seq_pos, cd->decl_order.v[i].name, smap_val_i((int64_t)seq_order.n - 1));
        }
    for (size_t i = 0; i < cd->char_tbl.n; i++) {
        const StrList *t = fd_src_table(cd, cd->char_tbl.v[i]);
        if (!t) continue;
        for (size_t k = 0; k < t->n; k++)
            if (strcmp(t->v[k], "0")) smap_set(&referenced, t->v[k], smap_val_i(1));
    }
    for (size_t g = 0; g < cd->char_tbl.n; g++) {
        const char *tsym = cd->char_tbl.v[g];
        const StrList *t;
        IntVec zeros = {0};
        if (!strcmp(tsym, "0") || !(t = fd_src_table(cd, tsym))) continue;
        for (size_t k = 0; k < t->n; k++) VEC_PUSH(&zeros, 0);
        VEC_PUSH(&out->group_tables.lists, zeros);
        fd_gt_add(&out->group_tables, (int64_t)g, out->group_tables.lists.n - 1);
        for (size_t a = 0; a < t->n; a++) {
            const char *ssym = t->v[a], *cur = ssym;
            SmapVal pv;
            bool has_i = smap_get(&seq_pos, ssym, &pv);
            int64_t i = has_i ? pv.i : 0;
            if (!strcmp(ssym, "0") || !fd_seq(cd, ssym)) continue;
            run.n = 0;
            for (;;) {
                const CharSequence *s = fd_seq(cd, cur);
                bool done = false;
                if (!s) util_die("KeyError: '%s' (from_char_data sequences)", cur);
                for (size_t k = 0; k < s->items.n; k++) {
                    if (s->items.v[k].kind != SEQ_ITEM_FRAME) continue;
                    CGFrame f = s->items.v[k].frame;
                    f.prm &= 0xFF; /* the DAT byte, as read_frames gives it: the literal -128 is 0x80 */
                    VEC_PUSH(&run, f);
                    if (s->items.v[k].frame.end & 0x80) {
                        done = true;
                        break;
                    }
                }
                if (done) break;
                if (!has_i) break;
                i++;
                if (i >= (int64_t)seq_order.n || smap_get(&referenced, seq_order.v[i], NULL) || !fd_seq(cd, seq_order.v[i])) break;
                cur = seq_order.v[i];
            }
            if (run.n) fd_anims_set(&out->anims, (int64_t)g, (int64_t)a, run.v, run.n);
        }
    }
    frame_data_read_flat_rows_source(cd, &out->anims, &flat);
    for (size_t i = 0; i < flat.rows.n; i++) flat.rows.v[i].prm &= 0xFF; /* the DAT byte, as above */
    out->char_id = char_id;
    out->source = "source";
    for (size_t i = 0; i < cd->spr_prm.n; i++) VEC_PUSH(&out->spr_prm, cd->spr_prm.v[i]);
    fd_copy_boxes(&out->frame_boxes, &cd->frame_boxes);
    out->hit_boxes = c_data_hit_boxes_copy(cd->hit_boxes.v, cd->hit_boxes.n);
    fd_copy_hits(&out->hit_data, &cd->hit_data);
    out->path = NULL;
    out->rows = flat.rows;
    out->start = flat.start;
    out->loop = flat.loop;
    out->has_image = false;
    if (char_id == 0x30 && cd->char_tbl.n > 27) {
        size_t len;
        uint8_t *buf = c_data_compile_char_bin(cd,&len);
        fd_omega_short_boxes(out,buf,len,u32_at(buf,len,(int64_t)cd->spr_prm.n*16+27*4));
        free(buf);
    }
    VEC_FREE(&run);
    strlist_free(&seq_order);
    smap_free(&seq_pos);
    smap_free(&referenced);
}

static FdStatus fd_from_source(const char *repo_root, int64_t char_id, FdPlDatCharData *out, char **err)
{
    CharSourceData cd;
    char *cerr = NULL;
    if (!c_data_load_character(repo_root, char_id, &cd, &cerr)) {
        /* c_data's texts: "cannot read <path>" where the Python raises FileNotFoundError, "Could not find ..." where it
         * raises ValueError */
        FdStatus st = util_startswith(cerr, "cannot read ") ? FD_ERR_NOT_FOUND : FD_ERR_VALUE;
        *err = cerr;
        return st;
    }
    frame_data_from_char_data(char_id, &cd, out);
    c_data_free(&cd);
    return FD_OK;
}

FdStatus frame_data_load_char_binary(const char *repo_root, int64_t char_id, const char *disc_dir, FdPlDatCharData *out,
                                     char **err)
{
    char *d = disc_dir && disc_dir[0] ? util_xstrdup(disc_dir) : frame_data_default_disc_dir(repo_root);
    char *p = frame_data_pl_dat_path(char_id, d);
    char msg[1024];
    PlDatArchive arc;
    FdCharPart part;
    FdFlatRows flat;
    memset(out, 0, sizeof *out);
    *err = NULL;
    free(d);
    if (!util_file_exists(p)) {
        free(p);
        return fd_from_source(repo_root, char_id, out, err);
    }
    if (!pl_dat_open(&arc, p, msg, sizeof msg)) {
        /* pl_dat_open's texts: "<path> is too small (n bytes)" where the Python raises ValueError, "cannot read <path>"
         * where read_bytes raises an OSError (the file exists, so not FileNotFoundError) */
        FdStatus st = strstr(msg, " is too small (") ? FD_ERR_VALUE : FD_ERR_OS;
        *err = util_xstrdup(msg);
        free(p);
        return st;
    }
    frame_data_read_char_part(arc.parts[5].ptr, arc.parts[5].len, char_id, &part);
    frame_data_read_flat_rows_binary(arc.parts[5].ptr, arc.parts[5].len, &part.group_tables, &part.anims, &flat);
    out->char_id = char_id;
    out->source = "binary";
    out->spr_prm = part.spr_prm;
    out->char_tbl = part.char_tbl;
    out->group_tables = part.group_tables;
    out->anims = part.anims;
    frame_data_read_frame_boxes(arc.parts[6].ptr, arc.parts[6].len, &out->frame_boxes);
    frame_data_read_hit_data(arc.parts[8].ptr, arc.parts[8].len, &out->hit_data);
    out->path = p;
    out->rows = flat.rows;
    out->start = flat.start;
    out->loop = flat.loop;
    out->has_image = true;
    out->image_len = arc.parts[5].len;
    if (char_id == 0x30 && out->char_tbl.n > 27)
        fd_omega_short_boxes(out,arc.parts[5].ptr,arc.parts[5].len,out->char_tbl.v[27]);
    out->image = NULL;
    if (arc.parts[5].len) {
        out->image = util_xmalloc(arc.parts[5].len);
        memcpy(out->image, arc.parts[5].ptr, arc.parts[5].len);
    }
    pl_dat_close(&arc);
    return FD_OK;
}

/* ---- the row tests ---- */

int64_t frame_data_frame_duration(const CGFrame *fr, int64_t hold_dur, bool *is_hold)
{
    int64_t c = fr->ctr & 0xFF;
    if (is_hold) *is_hold = false;
    if (c == 0) return 0;
    if (c == 255) {
        if (is_hold) *is_hold = true;
        return hold_dur;
    }
    return c;
}

bool frame_data_frame_is_active(const CGFrame *fr, const FrameBox *frame_boxes, size_t n_frame_boxes, bool count_atk_flag)
{
    FrameBox fb;
    int64_t atck2_signed;
    bool has_hitbox;
    if (fr->box >= 0 && (uint64_t)fr->box < n_frame_boxes) fb = frame_boxes[fr->box];
    else memset(&fb, 0, sizeof fb);
    atck2_signed = fb.atck_box2 >= 0x8000 ? fb.atck_box2 - 0x10000 : fb.atck_box2;
    has_hitbox = (fb.atck_box & CONST_BOX_MASK) || (atck2_signed > 0 && (atck2_signed & CONST_BOX_MASK));
    if (count_atk_flag && (fr->atck & CONST_ATK)) has_hitbox = true;
    return has_hitbox && !(fr->atck & CONST_ATE);
}
