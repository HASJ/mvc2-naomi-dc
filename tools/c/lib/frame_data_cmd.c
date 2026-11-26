/* frame_data_cmd: see frame_data_cmd.h. Ported from tools/move_editor/frame_data.py, from `class CommandNormal` to the end,
 * function for function and in the Python's order, with the Python name in a comment.
 *
 * One helper comes from above line 1831 of frame_data.py, with what it reads of tools/sel_move_names.py: `_move_names`
 * (with `sel_move_names.read_moves`, `clean`, `NAMES` and `SKIP`) is a static copy here, fd3_move_names. Task FD1 ports
 * `_move_names` into frame_data at the same time; the supervisor joins the two when both have landed. The Python reads
 * the plXX_def.h files of the repo that holds its own tools/ folder; the C reads those of the root it is given.
 *
 * Every pattern is the Python's text, run through pyre. Python's str indices are byte offsets here: the sources are
 * ASCII. */
#include "frame_data_cmd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "csrc.h"
#include "move_catalog.h"
#include "move_catalog_src.h"
#include "pyre.h"
#include "util.h"

#define RE(pat, fl) pyre_cached((pat), (fl))

/* ---- the patterns, as the Python writes them ---- */

#define RE_SINT8_TBL "\\bSint8\\s+(\\w+)\\s*\\[\\s*4\\s*\\]\\s*=\\s*\\{([^}]*)\\}"
#define RE_SWITCH "switch\\s*\\(\\s*pl_w->nml_no\\s*\\)\\s*\\{"
#define RE_CHAR_SET "pl_char_set\\s*\\(\\s*pl_w\\s*,\\s*(\\w+)\\s*,\\s*([\\w>.\\-]+(?:\\s*\\+\\s*\\d+)?)\\s*\\)"
#define RE_IF_LEVER "\\bif\\s*\\(([^{};]*\\batck_lever\\b[^{};]*)\\)"
#define RE_CASE "\\bcase\\s+(0x[0-9a-fA-F]+|\\d+)\\s*:"
#define RE_GRP_ASSIGN "char_no\\.b\\.grp\\s*=\\s*(\\w+)"
#define RE_NO_ASSIGN "char_no\\.b\\.no\\s*=\\s*(\\w+)"
#define RE_NEGATED "!\\s*\\("
#define RE_LOCAL_ASSIGN "(?<![\\w.>])(\\w+)\\s*=\\s*(-?\\w+)\\s*;"
#define RE_ATCK_NO "\\batck_no\\s*=\\s*(\\w+)"
#define RE_IF "\\bif\\s*\\("
#define RE_ELSE "\\s*else\\b(?!\\s*if\\b)\\s*"
#define RE_POWER_TYPE "\\bpower_type\\b"
#define RE_NML_NO_EQ "\\bnml_no\\s*==\\s*(\\d+)"
#define RE_NOT_NML_NO "!\\s*pl_w->nml_no\\b"
#define RE_NOT_PK "!\\s*pl_w->atck_pk\\b"
#define RE_PK_EQ "\\batck_pk\\s*==\\s*(\\d+)"
#define RE_PK "\\bpl_w->atck_pk\\b"
#define RE_NOT_STANCE "!\\s*pl_w->pl_stance\\b"
#define RE_STANCE "\\bpl_stance\\b"
#define RE_NO_FROM_NML "\\bno\\s*=\\s*pl_w->nml_no\\b"
#define RE_NO_EQ "(?<![\\w>.])no\\s*==\\s*(\\d+)"
#define RE_CHAIN_TBL "\\bchain_tbl\\s*=\\s*(\\w+)"
#define RE_HEIGHT_IF "\\bif\\s*\\(([^{};]*)\\)"
#define RE_POS_Y_GT "\\bpos\\.y\\b[^<>]*>"
#define RE_LT_POS_Y "<[^<>]*\\bpos\\.y\\b"
#define RE_CMT_SPLIT "[;,:]"
#define RE_CMT_PAREN "\\s*\\(.*"
#define RE_NAME_SPLIT "\\s+(?:when|but|while|if|so|and then)\\s+"
#define RE_STANCE_CASE "\\bcase\\s+STANCE_(AIR|CROUCH)\\s*:(.*?)(?=\\bcase\\s|\\bdefault\\s*:|\\Z)"
#define RE_CATCH_JMP "catch_ck_jmp\\s*\\[\\s*\\]\\s*\\)?\\s*\\([^)]*\\)\\s*=\\s*\\{([^}]*)\\}"
#define RE_THROW_HP "atck_pk\\s*!=\\s*0\\s*\\)\\s*return"
#define RE_THROW_HK "(?:!\\s*pl_w->atck_pk|atck_pk\\s*==\\s*0)\\s*\\)\\s*return"
#define RE_THROW_KICK "atck_pk\\s*==\\s*1"
#define RE_THROW_PUNCH "atck_pk\\s*==\\s*0|!\\s*pl_w->atck_pk"
#define RE_PLAIN_LEVER "\\bif\\s*\\([^{};]*atck_lever[^{};]*\\)\\s*\\{.*?\\}"

/* sel_move_names.py */
#define RE_SMN_NORMAL "^(standing|crouching|jumping) (light|medium|heavy) (punch|kick)\\b"
#define RE_SMN_DEFINE "^#define\\s+(pl([0-9a-f]{2})_sp_\\w+)\\s+(\\S+)\\s*(?:/\\*\\s*(.*?)\\s*\\*/)?"
#define RE_SMN_TAUNT "(the )?taunt"
#define RE_SMN_SNAPBACK "(the )?snapback"
#define RE_SMN_PAREN "\\s*\\([^)]*\\)"
#define RE_SMN_TAIL "\\s+(with both \\w+|at its strongest)$"
#define RE_SMN_AIR "(.+?),? in the air"

/* ---- the constants ---- */

/* NORMAL_FUNCS: function -> (animation group of the plain normal, stance, atck_pk), in the dict's order. */
typedef struct {
    const char *name;
    int64_t group;
    const char *stance;
    int64_t pk;
    const char *alias; /* _FUNC_ALIASES (one name each, or NULL) */
} NormalFunc;

static const NormalFunc NORMAL_FUNCS[6] = {
    {"stand_punch", 7, "stand", 0, "punch_s"}, {"stand_kick", 8, "stand", 1, "kick_s"},
    {"crouch_punch", 9, "crouch", 0, "punch_c"}, {"crouch_kick", 10, "crouch", 1, "kick_c"},
    {"jump_punch", 11, "jump", 0, NULL},        {"jump_kick", 12, "jump", 1, NULL},
};

static const NormalFunc *normal_func(const char *name)
{
    for (size_t i = 0; i < 6; i++)
        if (!strcmp(NORMAL_FUNCS[i].name, name)) return &NORMAL_FUNCS[i];
    util_die("KeyError: NORMAL_FUNCS[%s]", name);
}

static const char LEVELS[] = "LMH";
static const char *const KEY_ORDER[4] = {"KEY_BACK", "KEY_FORWARD", "KEY_UP", "KEY_DOWN"};
static const char *const KEY_RE[4] = {"\\bKEY_BACK\\b", "\\bKEY_FORWARD\\b", "\\bKEY_UP\\b", "\\bKEY_DOWN\\b"};
static const char *const KEY_WORD[4] = {"Back", "Forward", "Up", "Down"}; /* _KEY_WORD in _KEY_ORDER */
static const char LEVER_DIGIT[4] = {'4', '6', '8', '2'};                  /* _LEVER_DIGIT in _KEY_ORDER */
static const char CROUCH_DIGIT[4] = {'1', '3', '8', '2'};                 /* _CROUCH_DIGIT in _KEY_ORDER */
static const char *const DISPATCH_FUNCS[2] = {"nml_atck", "jump_atck"};
static const char *const COLS[4] = {"LP", "HP", "LK", "HK"};

static size_t key_index(const char *k)
{
    for (size_t i = 0; i < 4; i++)
        if (!strcmp(KEY_ORDER[i], k)) return i;
    util_die("KeyError: %s", k);
}

/* _LEVELS[case] + "PK"[pk], with the IndexError the Python raises past the end. */
static void button_of(int64_t kase, int64_t pk, char out[3])
{
    if (kase < -3 || kase > 2) util_die("IndexError: string index out of range (_LEVELS[%lld])", (long long)kase);
    if (pk < -2 || pk > 1) util_die("IndexError: string index out of range (\"PK\"[%lld])", (long long)pk);
    out[0] = LEVELS[kase < 0 ? kase + 3 : kase];
    out[1] = "PK"[pk < 0 ? pk + 2 : pk];
    out[2] = 0;
}

/* _PLAIN_GROUP[(stance, pk)] */
static int64_t plain_group(const char *stance, int64_t pk)
{
    int64_t base = !strcmp(stance, "stand") ? 7 : !strcmp(stance, "crouch") ? 9 : !strcmp(stance, "jump") ? 11 : -1;
    if (base < 0 || (pk != 0 && pk != 1)) util_die("KeyError: _PLAIN_GROUP[(%s, %lld)]", stance, (long long)pk);
    return base + pk;
}

/* ---- small helpers ---- */

/* s[a:b] for 0 <= a, b (clamped to the length, as Python's slice is). */
static char *slice(const char *s, size_t a, size_t b)
{
    size_t n = strlen(s);
    if (a > n) a = n;
    if (b > n) b = n;
    if (b < a) b = a;
    return util_xstrndup(s + a, b - a);
}

static char *cat3(const char *a, const char *b, const char *c)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, a);
    sb_puts(&sb, b);
    sb_puts(&sb, c);
    return sb_take(&sb);
}

static PyReMatch *re_search(const char *pat, int flags, const char *s)
{
    return pyre_search(RE(pat, flags), s, 0, PYRE_END);
}

static bool re_has(const char *pat, const char *s)
{
    PyReMatch *m = re_search(pat, 0, s);
    pyre_match_free(m);
    return m != NULL;
}

/* int(s) (base 10) of a text the Python lets raise on. */
static int64_t py_int10(const char *s)
{
    int64_t v;
    if (!util_py_int(s, 10, &v)) util_die("ValueError: invalid literal for int() with base 10: '%s'", s);
    return v;
}

static int cmp_char(const void *a, const void *b)
{
    return *(const unsigned char *)a - *(const unsigned char *)b;
}

/* ---- sel_move_names.py and _move_names (a static copy; FD1 ports _move_names) ---- */

static const char *const SMN_NAMES[][2] = {
    {"pl05_sp_formation_b_shot", "Formation B"},
    {"pl08_sp_leap", "Leaping Slash"},
    {"pl0a_sp_leap", "Power Leap"},
    {"pl0a_sp_team", "Team Hyper"},
    {"pl0e_sp_gamma", "Launcher"},
    {"pl10_sp_throw", "Throw"},
    {"pl10_sp_kick", "Kick"},
    {"pl10_sp_fire", "Gustaff Fire"},
    {"pl11_sp_heal", "Heal"},
    {"pl13_sp_throw", "Carry Throw"},
    {"pl13_sp_power", "Power Up"},
    {"pl14_sp_peach", "Peach"},
    {"pl15_sp_bite", "Bite"},
    {"pl18_sp_punch", "Dark Fist"},
    {"pl18_sp_thunder", "Dark Thunder"},
    {"pl18_sp_ball", "Dark Balls"},
    {"pl18_sp_pillar", "Dark Pillars"},
    {"pl18_sp_sweep", "Sweeping Blow"},
    {"pl18_sp_rush", "Charging Rush"},
    {"pl19_sp_bubble", "Bubbles"},
    {"pl19_sp_storm", "Shot Storm"},
    {"pl19_sp_beam", "Beam"},
    {"pl19_sp_blast", "Side Blast"},
    {"pl1a_sp_storm", "Shot Storm"},
    {"pl1a_sp_stomp", "Stomp"},
    {"pl1a_sp_jump", "Jumping Fire"},
    {"pl1a_sp_wave", "Floor Wave"},
    {"pl1a_sp_spray", "Shot Spray"},
    {"pl1a_sp_blast", "Blast"},
    {"pl1a_sp_throw", "Leaping Throw"},
    {"pl1a_sp_flame", "Dark Flames"},
    {"pl1c_sp_buster", "Mega Buster"},
    {"pl2b_sp_06", "Berserker Claw"},
    {"pl30_sp_counter_a", "Variable Counter"},
    {"pl30_sp_counter_g", "Variable Counter"},
    {"pl31_sp_swords", "Dancing Sword"},
    {"pl35_sp_gamma", "Launcher"},
};
static const char *const SMN_SKIP[] = {"pl18_sp_change", "pl19_sp_change", "pl1a_sp_win", "pl1a_sp_win_voice", "pl1a_sp_sink", "pl1a_sp_fade"};
#define SMN_CHARS 0x3B

static const char *smn_name(const char *macro)
{
    for (size_t i = 0; i < sizeof SMN_NAMES / sizeof SMN_NAMES[0]; i++)
        if (!strcmp(SMN_NAMES[i][0], macro)) return SMN_NAMES[i][1];
    return NULL;
}

static bool smn_skip(const char *macro)
{
    for (size_t i = 0; i < sizeof SMN_SKIP / sizeof SMN_SKIP[0]; i++)
        if (!strcmp(SMN_SKIP[i], macro)) return true;
    return false;
}

/* sel_move_names.clean: NULL is None. */
static char *smn_clean(const char *comment)
{
    PyReMatch *m = pyre_match(RE(RE_SMN_NORMAL, PYRE_I), comment, 0, PYRE_END);
    if (m) {
        char *g1 = pyre_m_group(m, 1), *g2 = pyre_m_group(m, 2), *g3 = pyre_m_group(m, 3);
        StrBuf sb;
        sb_init(&sb);
        for (size_t i = 0; g1[i]; i++) { /* str.capitalize() */
            char c = g1[i];
            if (i == 0 && c >= 'a' && c <= 'z') c = (char)(c - 32);
            if (i > 0 && c >= 'A' && c <= 'Z') c = (char)(c + 32);
            sb_putc(&sb, c);
        }
        sb_putc(&sb, ' ');
        sb_putc(&sb, (char)(g2[0] >= 'a' && g2[0] <= 'z' ? g2[0] - 32 : g2[0]));
        bool punch = strlen(g3) == 5;
        for (size_t i = 0; punch && g3[i]; i++)
            if ((g3[i] | 0x20) != "punch"[i]) punch = false;
        sb_putc(&sb, punch ? 'P' : 'K');
        free(g1);
        free(g2);
        free(g3);
        pyre_match_free(m);
        return sb_take(&sb);
    }
    if ((m = pyre_fullmatch(RE(RE_SMN_TAUNT, PYRE_I), comment, 0, PYRE_END))) {
        pyre_match_free(m);
        return util_xstrdup("Taunt");
    }
    if ((m = pyre_fullmatch(RE(RE_SMN_SNAPBACK, PYRE_I), comment, 0, PYRE_END))) {
        pyre_match_free(m);
        return util_xstrdup("Snapback");
    }
    StrList p1 = util_py_split(comment, ":");
    StrList p2 = util_py_split(p1.v[0], ",");
    char *n0 = pyre_sub(RE(RE_SMN_PAREN, 0), "", p2.v[0], 0);
    char *name = util_py_strip(n0);
    free(n0);
    strlist_free(&p1);
    strlist_free(&p2);
    char *n1 = pyre_sub(RE(RE_SMN_TAIL, 0), "", name, 0);
    free(name);
    name = n1;
    if ((m = pyre_fullmatch(RE(RE_SMN_AIR, 0), name, 0, PYRE_END))) {
        char *g = pyre_m_group(m, 1);
        char *air = cat3("Air ", g, "");
        free(g);
        free(name);
        name = air;
        pyre_match_free(m);
    }
    if (!name[0] || !(name[0] >= 'A' && name[0] <= 'Z')) {
        free(name);
        return NULL;
    }
    return name;
}

static bool names_loaded;
static StrMap names_by_char[SMN_CHARS]; /* macro -> name (malloc'ed) */
static StrMap names_empty;

static void names_free(void)
{
    if (!names_loaded) return;
    for (int ch = 0; ch < SMN_CHARS; ch++) {
        size_t it = 0;
        const char *k;
        SmapVal v;
        while (smap_next(&names_by_char[ch], &it, &k, &v)) free(v.p);
        smap_free(&names_by_char[ch]);
    }
    names_loaded = false;
}

/* _move_names(repo_root, char_id), with sel_move_names.read_moves() read once (the Python's _NAME_CACHE). */
static const StrMap *fd3_move_names(const char *root, int64_t char_id)
{
    if (!names_loaded) {
        for (int ch = 0; ch < SMN_CHARS; ch++) {
            smap_init(&names_by_char[ch]);
            char rel[64];
            snprintf(rel, sizeof rel, "include/pl%02x_def.h", ch);
            char *path = util_path_join(root, rel);
            char *text = util_read_text(path);
            if (!text) util_die("FileNotFoundError: %s", path);
            StrList lines = util_py_splitlines(text, false);
            for (size_t i = 0; i < lines.n; i++) {
                PyReMatch *m = pyre_match(RE(RE_SMN_DEFINE, 0), lines.v[i], 0, PYRE_END);
                if (!m) continue;
                char *macro = pyre_m_group(m, 1);
                if (smn_skip(macro)) {
                    free(macro);
                    pyre_match_free(m);
                    continue;
                }
                char *cmt = pyre_m_group(m, 4);
                const char *fixed = smn_name(macro);
                char *name = fixed ? util_xstrdup(fixed) : smn_clean(cmt ? cmt : "");
                if (name) {
                    char *num = pyre_m_group(m, 3);
                    int64_t v;
                    if (!util_py_int(num, 0, &v)) util_die("ValueError: invalid literal for int() with base 0: '%s'", num);
                    free(num);
                    SmapVal old;
                    if (smap_get(&names_by_char[ch], macro, &old)) free(old.p);
                    smap_set(&names_by_char[ch], macro, smap_val_p(name));
                }
                free(cmt);
                free(macro);
                pyre_match_free(m);
            }
            strlist_free(&lines);
            free(text);
            free(path);
        }
        names_loaded = true;
    }
    if (char_id < 0 || char_id >= SMN_CHARS) return &names_empty;
    return &names_by_char[char_id];
}

/* ---- _NmlSource and _nml_source ---- */

typedef VEC(int64_t) I64Vec;

typedef struct {
    StrMap funcs;  /* name -> CFunc* */
    StrMap texts;  /* name -> CFunc.text (malloc'ed) */
    StrMap tables; /* name -> I64Vec* */
    McDefs *defs;
    const StrMap *names;
    char *text; /* the file without comments */
} NmlSource;

static void nml_source_free(NmlSource *s)
{
    if (!s) return;
    size_t it = 0;
    const char *k;
    SmapVal v;
    while (smap_next(&s->texts, &it, &k, &v)) free(v.p);
    smap_free(&s->texts);
    it = 0;
    while (smap_next(&s->tables, &it, &k, &v)) {
        I64Vec *t = v.p;
        VEC_FREE(t);
        free(t);
    }
    smap_free(&s->tables);
    csrc_funcs_free(&s->funcs);
    move_catalog_src_defs_free(s->defs);
    free(s->text);
    free(s);
}

/* fn.text of src.funcs[name], or NULL when the function is not there. */
static const char *fn_text(const NmlSource *s, const char *name)
{
    SmapVal v;
    return smap_get(&s->texts, name, &v) ? v.p : NULL;
}

/* src.tables.get(name, []) */
static const I64Vec *table_get(const NmlSource *s, const char *name)
{
    static const I64Vec empty;
    SmapVal v;
    return smap_get(&s->tables, name, &v) ? v.p : &empty;
}

typedef struct {
    char *root;
    int64_t id;
    NmlSource *src;
} NmlCacheEnt;
static VEC(NmlCacheEnt) nml_cache;

/* _nml_source(repo_root, char_id): NULL is None. */
static const NmlSource *nml_source(const char *root, int64_t char_id)
{
    for (size_t i = 0; i < nml_cache.n; i++)
        if (nml_cache.v[i].id == char_id && !strcmp(nml_cache.v[i].root, root)) return nml_cache.v[i].src;
    char rel[64];
    snprintf(rel, sizeof rel, "src/s_pl%02llx.c", (long long)char_id);
    char *p = util_path_join(root, rel);
    NmlSource *out = NULL;
    if (util_file_exists(p)) {
        char *raw = util_read_text(p);
        if (!raw) util_die("cannot read %s", p);
        char *stripped = csrc_strip_comments(raw);
        free(raw);
        out = util_xcalloc(1, sizeof *out);
        smap_init(&out->tables);
        PyReIter *it = pyre_finditer(RE(RE_SINT8_TBL, 0), stripped, 0, PYRE_END);
        PyReMatch *m;
        while ((m = pyre_iter_next(it))) {
            char *name = pyre_m_group(m, 1), *body = pyre_m_group(m, 2);
            StrList parts = util_py_split(body, ",");
            I64Vec vals = {0};
            bool ok = true;
            for (size_t i = 0; ok && i < parts.n; i++) {
                char *x = util_py_strip(parts.v[i]);
                int64_t v;
                if (x[0]) {
                    if (util_py_int(x, 0, &v)) VEC_PUSH(&vals, v);
                    else ok = false;
                }
                free(x);
            }
            if (ok) {
                SmapVal old;
                if (smap_get(&out->tables, name, &old)) {
                    VEC_FREE((I64Vec *)old.p);
                    free(old.p);
                }
                I64Vec *t = util_xmalloc(sizeof *t);
                *t = vals;
                smap_set(&out->tables, name, smap_val_p(t));
            } else {
                VEC_FREE(&vals);
            }
            strlist_free(&parts);
            free(name);
            free(body);
            pyre_match_free(m);
        }
        pyre_iter_free(it);
        out->funcs = csrc_parse_functions(stripped);
        smap_init(&out->texts);
        size_t fi = 0;
        const char *k;
        SmapVal v;
        while (smap_next(&out->funcs, &fi, &k, &v)) smap_set(&out->texts, k, smap_val_p(csrc_func_text(v.p)));
        out->defs = move_catalog_src_parse_defs(root, (int)char_id);
        out->names = fd3_move_names(root, char_id);
        out->text = stripped;
    }
    free(p);
    NmlCacheEnt e = {util_xstrdup(root), char_id, out};
    VEC_PUSH(&nml_cache, e);
    return out;
}

void frame_data_cmd_caches_clear(void)
{
    for (size_t i = 0; i < nml_cache.n; i++) {
        free(nml_cache.v[i].root);
        nml_source_free(nml_cache.v[i].src);
    }
    VEC_FREE(&nml_cache);
    names_free();
}

/* ---- the text readers ---- */

/* _balanced(text, open_idx): the index just past the `}` that closes the `{` at open_idx. */
static size_t balanced(const char *text, size_t open_idx)
{
    size_t n = strlen(text);
    int64_t depth = 0;
    for (size_t i = open_idx; i < n; i++) {
        if (text[i] == '{') depth++;
        else if (text[i] == '}') {
            depth--;
            if (depth == 0) return i + 1;
        }
    }
    return n;
}

/* A dict int -> str in insertion order (a repeated key keeps its place with the later value). */
typedef struct {
    int64_t kase;
    char *body;
} Case;
typedef VEC(Case) CaseVec;

static void cases_free(CaseVec *v)
{
    for (size_t i = 0; i < v->n; i++) free(v->v[i].body);
    VEC_FREE(v);
}

static int cmp_case(const void *a, const void *b)
{
    const Case *x = a, *y = b;
    return x->kase < y->kase ? -1 : x->kase > y->kase;
}

/* _switch_cases(text) */
static CaseVec switch_cases(const char *text)
{
    CaseVec cases = {0};
    PyReMatch *m = re_search(RE_SWITCH, 0, text);
    if (!m) return cases;
    size_t mend = (size_t)pyre_m_end(m, 0);
    pyre_match_free(m);
    size_t end = balanced(text, mend - 1);
    char *body = slice(text, mend, end - 1);
    VEC(PyReMatch *) marks = {0};
    PyReIter *it = pyre_finditer(RE(RE_CASE, 0), body, 0, PYRE_END);
    PyReMatch *cm;
    while ((cm = pyre_iter_next(it))) VEC_PUSH(&marks, cm);
    pyre_iter_free(it);
    for (size_t i = 0; i < marks.n; i++) {
        size_t stop = i + 1 < marks.n ? (size_t)pyre_m_start(marks.v[i + 1], 0) : strlen(body);
        char *num = pyre_m_group(marks.v[i], 1);
        int64_t k;
        if (!util_py_int(num, 0, &k)) util_die("ValueError: invalid literal for int() with base 0: '%s'", num);
        free(num);
        char *b = slice(body, (size_t)pyre_m_end(marks.v[i], 0), stop);
        size_t j = 0;
        while (j < cases.n && cases.v[j].kase != k) j++;
        if (j < cases.n) {
            free(cases.v[j].body);
            cases.v[j].body = b;
        } else {
            Case c = {k, b};
            VEC_PUSH(&cases, c);
        }
    }
    for (size_t i = 0; i < marks.n; i++) pyre_match_free(marks.v[i]);
    VEC_FREE(&marks);
    free(body);
    return cases;
}

/* _branch_body(block, after): the body (malloc'ed) and the index after it. */
static char *branch_body(const char *block, size_t after, size_t *end)
{
    size_t n = strlen(block), i = after;
    while (i < n && util_py_isspace((unsigned char)block[i])) i++;
    if (i < n && block[i] == '{') {
        size_t e = balanced(block, i);
        *end = e;
        return slice(block, i + 1, e - 1);
    }
    const char *semi = i <= n ? strchr(block + i, ';') : NULL;
    size_t j = semi ? (size_t)(semi - block) + 1 : n;
    *end = j;
    return slice(block, i, j);
}

/* _num_or_sym(tok, defs): false is None. */
static bool num_or_sym(const char *tok, const McDefs *defs, int64_t *out)
{
    char *t = util_py_strip(tok);
    SmapVal v;
    bool ok;
    if (smap_get(&defs->values, t, &v)) {
        *out = v.i;
        ok = true;
    } else {
        ok = util_py_int(t, 0, out);
    }
    free(t);
    return ok;
}

/* _state_of(body, fgrp, case, defs) */
static void state_of(const char *body, int64_t fgrp, int64_t kase, const McDefs *defs, int64_t *grp, int64_t *anim)
{
    int64_t v;
    *grp = fgrp;
    *anim = kase;
    PyReMatch *mg = re_search(RE_GRP_ASSIGN, 0, body), *ma = re_search(RE_NO_ASSIGN, 0, body);
    if (mg) {
        char *g = pyre_m_group(mg, 1);
        if (num_or_sym(g, defs, &v)) *grp = v;
        free(g);
    }
    if (ma) {
        char *g = pyre_m_group(ma, 1);
        if (num_or_sym(g, defs, &v)) *anim = v;
        free(g);
    }
    pyre_match_free(mg);
    pyre_match_free(ma);
    PyReMatch *cs = re_search(RE_CHAR_SET, 0, body);
    if (cs) {
        char *g1 = pyre_m_group(cs, 1), *g2 = pyre_m_group(cs, 2);
        int64_t g, a;
        bool hg = num_or_sym(g1, defs, &g), ha = num_or_sym(g2, defs, &a);
        if (hg) *grp = g;
        if (ha) *anim = a;
        free(g1);
        free(g2);
        pyre_match_free(cs);
    }
}

/* _without_negated(cond). The pattern `!\s*\(` can only match where the text has a `!`, so the C tries it only there. */
static char *without_negated(const char *cond)
{
    size_t n = strlen(cond), i = 0;
    StrBuf out;
    sb_init(&out);
    while (i < n) {
        PyReMatch *m = cond[i] == '!' ? pyre_match(RE(RE_NEGATED, 0), cond, i, PYRE_END) : NULL;
        if (!m) {
            sb_putc(&out, cond[i]);
            i++;
            continue;
        }
        int64_t depth = 0;
        size_t j = (size_t)pyre_m_end(m, 0) - 1;
        pyre_match_free(m);
        while (j < n) {
            depth += cond[j] == '(';
            depth -= cond[j] == ')';
            j++;
            if (depth == 0) break;
        }
        i = j;
    }
    return sb_take(&out);
}

/* _lever_keys(cond) */
size_t fd_lever_keys(const char *cond, const char *keys[4])
{
    char *c = without_negated(cond);
    size_t n = 0;
    for (size_t k = 0; k < 4; k++)
        if (re_has(KEY_RE[k], c)) keys[n++] = KEY_ORDER[k];
    free(c);
    return n;
}

/* _switch_tail(text) */
static char *switch_tail(const char *text)
{
    PyReMatch *m = re_search(RE_SWITCH, 0, text);
    if (!m) return util_xstrdup("");
    size_t e = (size_t)pyre_m_end(m, 0);
    pyre_match_free(m);
    return slice(text, balanced(text, e - 1), strlen(text));
}

/* _Pick */
typedef struct {
    int64_t group, anim;
    char *atck_sym;
    bool has_atck_no;
    int64_t atck_no;
} Pick;

/* _pick's env: name -> the token last assigned (malloc'ed). */
static const char *env_get(const StrMap *env, const char *k)
{
    SmapVal v;
    return smap_get(env, k, &v) ? v.p : NULL;
}

/* _pick.follow: malloc'ed. */
static char *pick_follow(const StrMap *env, const char *tok)
{
    StrMap seen;
    smap_init(&seen);
    const char *cur = tok, *nxt;
    while ((nxt = env_get(env, cur)) && !smap_get(&seen, cur, NULL)) {
        smap_set(&seen, cur, smap_val_i(1));
        cur = nxt;
    }
    char *r = util_xstrdup(cur);
    smap_free(&seen);
    return r;
}

/* _pick.last: malloc'ed, "" when nothing matches. */
static char *pick_last(const StrMap *env, const char *pat, const char *scope)
{
    PyReFindall f = pyre_findall(RE(pat, 0), scope, 0, PYRE_END);
    char *r = f.n ? pick_follow(env, f.v[(f.n - 1) * (size_t)f.width]) : util_xstrdup("");
    pyre_findall_free(&f);
    return r;
}

/* _pick(scope, tail, fgrp, case, defs) */
static Pick pick(const char *scope, const char *tail, int64_t fgrp, int64_t kase, const McDefs *defs)
{
    StrMap env;
    smap_init(&env);
    PyReIter *it = pyre_finditer(RE(RE_LOCAL_ASSIGN, 0), scope, 0, PYRE_END);
    PyReMatch *m;
    while ((m = pyre_iter_next(it))) {
        char *k = pyre_m_group(m, 1), *v = pyre_m_group(m, 2);
        SmapVal old;
        if (smap_get(&env, k, &old)) free(old.p);
        smap_set(&env, k, smap_val_p(v));
        free(k);
        pyre_match_free(m);
    }
    pyre_iter_free(it);

    Pick p = {fgrp, kase, NULL, false, 0};
    int64_t v;
    char *lg = pick_last(&env, RE_GRP_ASSIGN, scope);
    if (lg[0]) {
        char *lg2 = pick_last(&env, RE_GRP_ASSIGN, scope);
        if (num_or_sym(lg2, defs, &v)) p.group = v;
        free(lg2);
    }
    free(lg);
    char *ln = pick_last(&env, RE_NO_ASSIGN, scope);
    if (ln[0]) {
        char *ln2 = pick_last(&env, RE_NO_ASSIGN, scope);
        if (num_or_sym(ln2, defs, &v)) p.anim = v;
        free(ln2);
    }
    free(ln);

    PyReMatch *cs = NULL;
    const char *srcs[2] = {scope, tail};
    for (int s = 0; s < 2 && !cs; s++) {
        it = pyre_finditer(RE(RE_CHAR_SET, 0), srcs[s], 0, PYRE_END);
        while ((m = pyre_iter_next(it))) {
            pyre_match_free(cs);
            cs = m;
        }
        pyre_iter_free(it);
    }
    if (cs) {
        int64_t g, a;
        char *g1 = pyre_m_group(cs, 1), *g2 = pyre_m_group(cs, 2);
        char *f1 = pick_follow(&env, g1);
        bool hg = num_or_sym(f1, defs, &g);
        StrList expr = util_py_split(g2, "+");
        char *e0 = util_py_strip(expr.v[0]);
        char *f0 = pick_follow(&env, e0);
        bool ha = num_or_sym(f0, defs, &a);
        if (ha && expr.n == 2) a = util_add(a, py_int10(expr.v[1]));
        if (hg) p.group = g;
        if (ha) p.anim = a;
        free(f0);
        free(e0);
        strlist_free(&expr);
        free(f1);
        free(g1);
        free(g2);
        pyre_match_free(cs);
    }
    char *sym = pick_last(&env, RE_ATCK_NO, scope);
    if (!sym[0]) {
        free(sym);
        PyReMatch *am = re_search(RE_ATCK_NO, 0, tail);
        if (am) {
            char *g = pyre_m_group(am, 1);
            sym = pick_follow(&env, g);
            free(g);
            pyre_match_free(am);
        } else {
            sym = util_xstrdup("");
        }
    }
    p.atck_sym = sym;
    if (sym[0]) p.has_atck_no = num_or_sym(sym, defs, &p.atck_no);

    size_t ei = 0;
    const char *k;
    SmapVal ev;
    while (smap_next(&env, &ei, &k, &ev)) free(ev.p);
    smap_free(&env);
    return p;
}

/* _digits(stance, keys, diagonal): malloc'ed. */
static char *digits_of(const char *stance, const char *const *keys, size_t nkeys, bool diagonal)
{
    bool crouch = !strcmp(stance, "crouch");
    const char *table = crouch ? CROUCH_DIGIT : LEVER_DIGIT;
    char d[4];
    size_t n = 0;
    bool down = false, side = false;
    for (size_t i = 0; i < nkeys; i++) {
        if (!strcmp(keys[i], "KEY_DOWN")) down = true;
        if (!strcmp(keys[i], "KEY_BACK") || !strcmp(keys[i], "KEY_FORWARD")) side = true;
    }
    if (diagonal && !crouch && down && side) {
        for (size_t i = 0; i < nkeys; i++)
            if (!strcmp(keys[i], "KEY_BACK") || !strcmp(keys[i], "KEY_FORWARD")) d[n++] = CROUCH_DIGIT[key_index(keys[i])];
    } else {
        for (size_t i = 0; i < nkeys; i++) d[n++] = table[key_index(keys[i])];
    }
    qsort(d, n, 1, cmp_char);
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < n; i++) {
        if (i) sb_putc(&sb, '/');
        sb_putc(&sb, d[i]);
    }
    return sb_take(&sb);
}

/* _paren_end(text, open_idx) */
static size_t paren_end(const char *text, size_t open_idx)
{
    size_t n = strlen(text);
    int64_t depth = 0;
    for (size_t i = open_idx; i < n; i++) {
        depth += text[i] == '(';
        depth -= text[i] == ')';
        if (depth == 0) return i + 1;
    }
    return n;
}

/* One item of _top_ifs: (start, end, condition, body, else body or None). */
typedef struct {
    size_t start, end;
    char *cond, *body, *else_body; /* else_body NULL is None */
} TopIf;
typedef VEC(TopIf) TopIfVec;

static void top_ifs_free(TopIfVec *v)
{
    for (size_t i = 0; i < v->n; i++) {
        free(v->v[i].cond);
        free(v->v[i].body);
        free(v->v[i].else_body);
    }
    VEC_FREE(v);
}

/* _top_ifs(block) */
static TopIfVec top_ifs(const char *block)
{
    TopIfVec out = {0};
    size_t pos = 0;
    PyReIter *it = pyre_finditer(RE(RE_IF, 0), block, 0, PYRE_END);
    PyReMatch *m;
    while ((m = pyre_iter_next(it))) {
        size_t ms = (size_t)pyre_m_start(m, 0), me = (size_t)pyre_m_end(m, 0);
        pyre_match_free(m);
        if (ms < pos) continue;
        size_t open = 0, close_ = 0;
        for (size_t i = 0; i < ms; i++) {
            open += block[i] == '{';
            close_ += block[i] == '}';
        }
        if (open != close_) continue;
        size_t close = paren_end(block, me - 1), end;
        char *body = branch_body(block, close, &end);
        char *else_body = NULL;
        PyReMatch *em = pyre_match(RE(RE_ELSE, 0), block, end, PYRE_END);
        if (em) {
            size_t ee = (size_t)pyre_m_end(em, 0);
            pyre_match_free(em);
            else_body = branch_body(block, ee, &end);
        }
        TopIf t = {ms, end, slice(block, me, close - 1), body, else_body};
        VEC_PUSH(&out, t);
        pos = end;
    }
    pyre_iter_free(it);
    return out;
}

/* _without_ifs(block) */
static char *without_ifs(const char *block)
{
    TopIfVec ifs = top_ifs(block);
    StrBuf sb;
    sb_init(&sb);
    size_t pos = 0;
    for (size_t i = 0; i < ifs.n; i++) {
        char *piece = slice(block, pos, ifs.v[i].start);
        sb_puts(&sb, piece);
        sb_putc(&sb, '\n');
        free(piece);
        pos = ifs.v[i].end;
    }
    char *rest = slice(block, pos, strlen(block));
    sb_puts(&sb, rest);
    free(rest);
    top_ifs_free(&ifs);
    return sb_take(&sb);
}

/* _Leaf */
typedef struct {
    StrList conds;
    char *scope;
} Leaf;
typedef VEC(Leaf) LeafVec;

static void leaves_free(LeafVec *v)
{
    for (size_t i = 0; i < v->n; i++) {
        strlist_free(&v->v[i].conds);
        free(v->v[i].scope);
    }
    VEC_FREE(v);
}

static StrList conds_plus(const StrList *conds, const char *c)
{
    StrList r = {0};
    for (size_t i = 0; i < conds->n; i++) strlist_push(&r, conds->v[i]);
    strlist_push(&r, c);
    return r;
}

/* _leaves(block, outer, conds, out) */
static void leaves(const char *block, const char *outer, const StrList *conds, LeafVec *out)
{
    char *wi = without_ifs(block);
    char *here = cat3(outer, "\n", wi);
    free(wi);
    TopIfVec ifs = top_ifs(block);
    for (size_t i = 0; i < ifs.n; i++) {
        char *neg = cat3("!( ", ifs.v[i].cond, " )");
        const char *bs[2] = {ifs.v[i].body, ifs.v[i].else_body};
        const char *cs[2] = {ifs.v[i].cond, neg};
        for (int k = 0; k < 2; k++) {
            if (!bs[k]) continue;
            size_t before = out->n;
            StrList c2 = conds_plus(conds, cs[k]);
            leaves(bs[k], here, &c2, out);
            if (out->n == before) {
                Leaf l = {c2, cat3(here, "\n", bs[k])};
                VEC_PUSH(out, l);
            } else {
                strlist_free(&c2);
            }
        }
        free(neg);
    }
    top_ifs_free(&ifs);
    free(here);
}

/* _copied_power(leaf) */
static bool copied_power(const Leaf *leaf)
{
    for (size_t i = 0; i < leaf->conds.n; i++) {
        char *c = without_negated(leaf->conds.v[i]);
        bool hit = re_has(RE_POWER_TYPE, c);
        free(c);
        if (hit) return true;
    }
    return false;
}

/* _function_body(text) */
static char *function_body(const char *text)
{
    const char *p = strchr(text, '{');
    if (!p) return util_xstrdup("");
    size_t i = (size_t)(p - text);
    return slice(text, i + 1, balanced(text, i) - 1);
}

/* _constraints(conds, fn_text): (cases, atck_pk, stance); a has_ flag false or a NULL stance is None. */
typedef struct {
    bool has_case;
    int64_t kase; /* cases is the set {kase} */
    bool has_pk;
    int64_t pk;
    const char *stance;
} Constraints;

static Constraints constraints(const StrList *conds, const char *fn_text)
{
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < conds->n; i++) {
        char *c = without_negated(conds->v[i]);
        if (i) sb_puts(&sb, " && ");
        sb_puts(&sb, c);
        free(c);
    }
    char *text = sb_take(&sb);
    Constraints r = {false, 0, false, 0, NULL};
    PyReMatch *m;
    if ((m = re_search(RE_NML_NO_EQ, 0, text))) {
        char *g = pyre_m_group(m, 1);
        r.has_case = true;
        r.kase = py_int10(g);
        free(g);
        pyre_match_free(m);
    } else if (re_has(RE_NOT_NML_NO, text)) {
        r.has_case = true;
        r.kase = 0;
    }
    if (re_has(RE_NOT_PK, text)) {
        r.has_pk = true;
        r.pk = 0;
    } else if ((m = re_search(RE_PK_EQ, 0, text))) {
        char *g = pyre_m_group(m, 1);
        r.has_pk = true;
        r.pk = py_int10(g);
        free(g);
        pyre_match_free(m);
    } else if (re_has(RE_PK, text)) {
        r.has_pk = true;
        r.pk = 1;
    }
    if (re_has(RE_NOT_STANCE, text)) r.stance = "stand";
    else if (re_has(RE_STANCE, text)) r.stance = "crouch";
    if (re_has(RE_NO_FROM_NML, fn_text)) {
        if ((m = re_search(RE_NO_EQ, 0, text))) {
            char *g = pyre_m_group(m, 1);
            int64_t k = py_int10(g);
            free(g);
            pyre_match_free(m);
            r.has_case = true;
            r.kase = k % 3;
            r.has_pk = true;
            r.pk = (k % 6) / 3;
            r.stance = k >= 6 ? "crouch" : "stand";
        }
    }
    free(text);
    return r;
}

/* _indexed_attack(text, name, index): malloc'ed, "" when not found. */
static char *indexed_attack(const char *text, const char *name, int64_t index)
{
    char *esc = pyre_escape(name);
    char *pat = cat3("\\b", esc, "\\s*\\[[^\\]]*\\]\\s*=\\s*\\{([^}]*)\\}");
    free(esc);
    PyReMatch *m = re_search(pat, 0, text);
    free(pat);
    StrList items = {0};
    if (m) {
        char *body = pyre_m_group(m, 1);
        StrList parts = util_py_split(body, ",");
        for (size_t i = 0; i < parts.n; i++) {
            char *x = util_py_strip(parts.v[i]);
            if (x[0]) strlist_push(&items, x);
            free(x);
        }
        strlist_free(&parts);
        free(body);
        pyre_match_free(m);
    }
    char *r = util_xstrdup(index >= 0 && (size_t)index < items.n ? items.v[index] : "");
    strlist_free(&items);
    return r;
}

/* One stick-direction branch of _case_branches: (keys, body, condition). */
typedef struct {
    const char *keys[4];
    size_t nkeys;
    char *body, *cond;
} Branch;
typedef VEC(Branch) BranchVec;

static void branches_free(BranchVec *v)
{
    for (size_t i = 0; i < v->n; i++) {
        free(v->v[i].body);
        free(v->v[i].cond);
    }
    VEC_FREE(v);
}

/* _case_branches(block, tail, fgrp, case, defs): the branches, the common text (malloc'ed) and the plain _Pick. */
static BranchVec case_branches(const char *block, const char *tail, int64_t fgrp, int64_t kase, const McDefs *defs, char **common_out,
                               Pick *plain)
{
    size_t pos = 0;
    BranchVec branches = {0};
    StrList common = {0}, plain_only = {0};
    PyReIter *it = pyre_finditer(RE(RE_IF_LEVER, 0), block, 0, PYRE_END);
    PyReMatch *m;
    while ((m = pyre_iter_next(it))) {
        size_t ms = (size_t)pyre_m_start(m, 0), me = (size_t)pyre_m_end(m, 0);
        if (ms < pos) {
            pyre_match_free(m);
            continue;
        }
        char *cond = pyre_m_group(m, 1);
        pyre_match_free(m);
        Branch b = {{0}, 0, NULL, NULL};
        b.nkeys = fd_lever_keys(cond, b.keys);
        char *piece = slice(block, pos, ms);
        strlist_push(&common, piece);
        free(piece);
        char *body = branch_body(block, me, &pos);
        if (!b.nkeys) {
            strlist_push(&common, body);
            free(body);
            free(cond);
            continue;
        }
        b.body = body;
        b.cond = cond;
        VEC_PUSH(&branches, b);
        PyReMatch *em = pyre_match(RE(RE_ELSE, 0), block, pos, PYRE_END);
        if (em) {
            size_t ee = (size_t)pyre_m_end(em, 0);
            pyre_match_free(em);
            char *else_body = branch_body(block, ee, &pos);
            strlist_push(&plain_only, else_body);
            free(else_body);
        }
    }
    pyre_iter_free(it);
    char *rest = slice(block, pos, strlen(block));
    strlist_push(&common, rest);
    free(rest);
    char *common_text = strlist_join(&common, "\n");
    char *po = strlist_join(&plain_only, "\n");
    char *scope = cat3(common_text, "\n", po);
    *plain = pick(scope, tail, fgrp, kase, defs);
    free(scope);
    free(po);
    strlist_free(&common);
    strlist_free(&plain_only);
    *common_out = common_text;
    return branches;
}

/* The function of NORMAL_FUNCS[i] or the first of its aliases that the source has: its name and text, or NULL. */
static const char *normal_fn(const NmlSource *src, const NormalFunc *nf, const char **name)
{
    const char *t = fn_text(src, nf->name);
    *name = nf->name;
    if (!t && nf->alias) {
        t = fn_text(src, nf->alias);
        *name = nf->alias;
    }
    return t;
}

/* ---- extract_plain_normals ---- */

FdPlainNormalVec frame_data_extract_plain_normals(const char *root, int64_t char_id)
{
    FdPlainNormalVec out = {0};
    const NmlSource *src = nml_source(root, char_id);
    if (!src) return out;
    for (size_t f = 0; f < 6; f++) {
        const NormalFunc *nf = &NORMAL_FUNCS[f];
        const char *fname;
        const char *text = normal_fn(src, nf, &fname);
        if (!text) continue;
        char *tail = switch_tail(text);
        CaseVec cases = switch_cases(text);
        qsort(cases.v, cases.n, sizeof cases.v[0], cmp_case);
        for (size_t i = 0; i < cases.n; i++) {
            if (cases.v[i].kase > 2) continue;
            char *common;
            Pick plain;
            BranchVec br = case_branches(cases.v[i].body, tail, nf->group, cases.v[i].kase, src->defs, &common, &plain);
            FdPlainNormal pn = {nf->group, cases.v[i].kase, plain.group, plain.anim, plain.atck_sym, plain.has_atck_no, plain.atck_no};
            VEC_PUSH(&out, pn);
            branches_free(&br);
            free(common);
        }
        cases_free(&cases);
        free(tail);
    }
    return out;
}

void frame_data_plain_normals_free(FdPlainNormalVec *v)
{
    for (size_t i = 0; i < v->n; i++) free(v->v[i].atck_sym);
    VEC_FREE(v);
}

/* ---- range_normal_variants ---- */

size_t frame_data_range_normal_variants(int64_t char_id, int64_t group, int64_t level, FdRangeVariant out[2])
{
    if (char_id != 0x25 || group < 7 || group >= 13 || level < 0 || level >= 3) return 0;
    static const int64_t base[6] = {0, 3, 6, 9, 12, 15};
    int64_t base_hit = base[group - 7];
    out[0].name = "near";
    out[0].anim = level;
    out[0].hit = base_hit + level;
    out[1].name = "far";
    out[1].anim = level + (group >= 11 ? 6 : 3);
    out[1].hit = 0x30 + base_hit + level;
    return 2;
}

/* ---- extract_command_normals ---- */

/* _height_test(text) */
static bool height_test(const char *text)
{
    bool found = false;
    PyReIter *it = pyre_finditer(RE(RE_HEIGHT_IF, 0), text, 0, PYRE_END);
    PyReMatch *m;
    while (!found && (m = pyre_iter_next(it))) {
        char *g = pyre_m_group(m, 1);
        char *c = util_replace(g, "->", ".");
        if (strstr(c, "ground_y") && (re_has(RE_POS_Y_GT, c) || re_has(RE_LT_POS_Y, c))) found = true;
        free(c);
        free(g);
        pyre_match_free(m);
    }
    pyre_iter_free(it);
    return found;
}

/* _cmd_name(src, sym, value, stance, keys, btn, condition): malloc'ed. */
static char *cmd_name(const NmlSource *src, const char *sym, bool has_value, int64_t value, const char *stance, const char *const *keys,
                      size_t nkeys, const char *btn, const char *condition)
{
    char *name = NULL;
    if (sym[0]) {
        SmapVal v;
        if (smap_get(src->names, sym, &v)) name = util_xstrdup(v.p);
    }
    if ((!name || !name[0]) && has_value && sym[0]) {
        const McDefRow *cmt = move_catalog_src_def_row(&src->defs->at_by_value, value);
        if (cmt && cmt->cmt && cmt->cmt[0]) {
            PyReSplit parts = pyre_split(RE(RE_CMT_SPLIT, 0), cmt->cmt, 0);
            char *sub = pyre_sub(RE(RE_CMT_PAREN, 0), "", parts.v[0], 0);
            free(name);
            name = util_py_strip(sub);
            free(sub);
            pyre_split_free(&parts);
        }
    }
    if (name && name[0]) {
        PyReSplit parts = pyre_split(RE(RE_NAME_SPLIT, 0), name, 0);
        char *n2 = util_py_strip(parts.v[0]);
        pyre_split_free(&parts);
        free(name);
        name = n2;
    } else {
        StrBuf sb;
        sb_init(&sb);
        sb_puts(&sb, !strcmp(stance, "jump") ? "Jump " : !strcmp(stance, "crouch") ? "Crouch " : "");
        for (size_t i = 0; i < nkeys; i++) {
            if (i) sb_puts(&sb, " / ");
            sb_puts(&sb, KEY_WORD[key_index(keys[i])]);
        }
        sb_putc(&sb, ' ');
        sb_puts(&sb, btn);
        char *raw = sb_take(&sb);
        free(name);
        name = util_py_strip(raw);
        free(raw);
    }
    if (condition[0]) {
        char *low = util_xstrdup(name);
        for (char *p = low; *p; p++)
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
        bool in = strstr(low, condition) != NULL;
        free(low);
        if (!in) {
            StrBuf sb;
            sb_init(&sb);
            sb_printf(&sb, "%s (%s)", name, condition);
            free(name);
            return sb_take(&sb);
        }
    }
    return name;
}

typedef struct {
    const NmlSource *src;
    FdCommandNormalVec *out;
    StrMap seen; /* "command\x01group\x01anim" */
} AddCtx;

/* extract_command_normals.add: takes the pick's atck_sym (copies it). */
static void cmd_add(AddCtx *cx, const char *fname, int64_t kase, const char *stance, int64_t pk, const char *const *keys, size_t nkeys,
                    const Pick *p, const char *chain_tbl, const char *height_text, bool diagonal)
{
    char *digits = digits_of(stance, keys, nkeys, diagonal);
    char btn[3];
    button_of(kase, pk, btn);
    StrBuf sb;
    sb_init(&sb);
    if (!strcmp(stance, "jump")) sb_printf(&sb, "j.%s%s", digits, btn);
    else sb_printf(&sb, "%s+%s", digits, btn);
    char *command = sb_take(&sb);
    free(digits);
    sb_printf(&sb, "%s\x01%lld\x01%lld", command, (long long)p->group, (long long)p->anim);
    char *key = sb_take(&sb);
    if (smap_get(&cx->seen, key, NULL)) {
        free(key);
        free(command);
        return;
    }
    smap_set(&cx->seen, key, smap_val_i(1));
    free(key);
    const char *condition = height_test(height_text) ? "high" : "";
    FdCommandNormal c;
    memset(&c, 0, sizeof c);
    c.command = command;
    c.name = cmd_name(cx->src, p->atck_sym, p->has_atck_no, p->atck_no, stance, keys, nkeys, btn, condition);
    c.func = util_xstrdup(fname);
    c.kase = kase;
    c.stance = stance;
    c.pk = pk;
    for (size_t i = 0; i < nkeys; i++) c.keys[i] = keys[i];
    c.nkeys = nkeys;
    c.group = p->group;
    c.anim = p->anim;
    c.has_atck_no = p->has_atck_no;
    c.atck_no = p->atck_no;
    c.atck_sym = util_xstrdup(p->atck_sym);
    c.chain_tbl = util_xstrdup(chain_tbl);
    c.condition = util_xstrdup(condition);
    VEC_PUSH(cx->out, c);
}

/* extract_command_normals.leaf_height */
static char *leaf_height(const Leaf *leaf)
{
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < leaf->conds.n; i++) {
        char *c = without_negated(leaf->conds.v[i]);
        if (i) sb_putc(&sb, ' ');
        sb_printf(&sb, "if( %s )", c);
        free(c);
    }
    return sb_take(&sb);
}

static char *join_and(const StrList *conds)
{
    return strlist_join(conds, " && ");
}

FdCommandNormalVec frame_data_extract_command_normals(const char *root, int64_t char_id)
{
    FdCommandNormalVec out = {0};
    const NmlSource *src = nml_source(root, char_id);
    if (!src) return out;
    AddCtx cx = {src, &out, {0}};
    smap_init(&cx.seen);

    for (size_t f = 0; f < 6; f++) {
        const NormalFunc *nf = &NORMAL_FUNCS[f];
        const char *fname = nf->name, *alias_name;
        const char *text = normal_fn(src, nf, &alias_name);
        if (!text) continue;
        char *tail = switch_tail(text);
        CaseVec cases = switch_cases(text);
        qsort(cases.v, cases.n, sizeof cases.v[0], cmp_case);
        for (size_t i = 0; i < cases.n; i++) {
            int64_t kase = cases.v[i].kase;
            if (kase > 2) continue;
            char *common;
            Pick plain;
            BranchVec br = case_branches(cases.v[i].body, tail, nf->group, kase, src->defs, &common, &plain);
            for (size_t b = 0; b < br.n; b++) {
                /* The branch overrides what the case sets for every direction; what it leaves alone stays the same. */
                char *scope = cat3(common, "\n", br.v[b].body);
                Pick got = pick(scope, tail, nf->group, kase, src->defs);
                free(scope);
                if (got.group == plain.group && got.anim == plain.anim && !strcmp(got.atck_sym, plain.atck_sym)) {
                    free(got.atck_sym);
                    continue; /* the plain normal */
                }
                PyReMatch *tbl = re_search(RE_CHAIN_TBL, 0, br.v[b].body);
                char *tname = tbl ? pyre_m_group(tbl, 1) : util_xstrdup("");
                pyre_match_free(tbl);
                StrBuf sb;
                sb_init(&sb);
                sb_printf(&sb, "if( %s ) { %s }", br.v[b].cond, br.v[b].body);
                char *ht = sb_take(&sb);
                cmd_add(&cx, fname, kase, nf->stance, nf->pk, br.v[b].keys, br.v[b].nkeys, &got, tname, ht, false);
                free(ht);
                free(tname);
                free(got.atck_sym);
            }
            branches_free(&br);
            free(common);
            free(plain.atck_sym);
        }
        cases_free(&cases);
        free(tail);
        /* Branches before the switch run for every strength unless their condition names one. */
        PyReMatch *sw = re_search(RE_SWITCH, 0, text);
        if (sw) {
            size_t ss = (size_t)pyre_m_start(sw, 0);
            pyre_match_free(sw);
            char *head = slice(text, 0, ss);
            char *head2 = cat3(head, "}", "");
            char *body = function_body(head2);
            LeafVec lv = {0};
            StrList none = {0};
            leaves(body, "", &none, &lv);
            for (size_t l = 0; l < lv.n; l++) {
                const Leaf *leaf = &lv.v[l];
                const char *keys[4];
                char *jc = join_and(&leaf->conds);
                size_t nkeys = fd_lever_keys(jc, keys);
                free(jc);
                Constraints cn = constraints(&leaf->conds, text);
                if (!nkeys || copied_power(leaf) || (cn.has_pk && cn.pk != nf->pk) || (cn.stance && strcmp(cn.stance, nf->stance)))
                    continue;
                int64_t direct[2] = {0, 2};
                const int64_t *cs = cn.has_case ? &cn.kase : direct;
                size_t ncs = cn.has_case ? 1 : 2;
                for (size_t c = 0; c < ncs; c++) {
                    Pick got = pick(leaf->scope, "", nf->group, cs[c], src->defs);
                    if (got.group != nf->group || got.anim != cs[c]) {
                        char *lh = leaf_height(leaf);
                        cmd_add(&cx, fname, cs[c], nf->stance, nf->pk, keys, nkeys, &got, "", lh, true);
                        free(lh);
                    }
                    free(got.atck_sym);
                }
            }
            leaves_free(&lv);
            free(body);
            free(head2);
            free(head);
        }
    }

    for (size_t d = 0; d < 2; d++) {
        const char *fname = DISPATCH_FUNCS[d];
        const char *text = fn_text(src, fname);
        if (!text || !strstr(text, "pl_char_set")) continue;
        char *body = function_body(text);
        LeafVec lv = {0};
        StrList none = {0};
        leaves(body, "", &none, &lv);
        for (size_t l = 0; l < lv.n; l++) {
            const Leaf *leaf = &lv.v[l];
            const char *keys[4];
            char *jc = join_and(&leaf->conds);
            size_t nkeys = fd_lever_keys(jc, keys);
            free(jc);
            Constraints cn = constraints(&leaf->conds, text);
            if (!strcmp(fname, "jump_atck")) cn.stance = "jump";
            if (!nkeys || copied_power(leaf) || !cn.has_pk || !cn.stance) continue; /* the button or the stance it is for is not in the conditions */
            int64_t direct[2] = {0, 2};
            const int64_t *cs = cn.has_case ? &cn.kase : direct;
            size_t ncs = cn.has_case ? 1 : 2;
            for (size_t c = 0; c < ncs; c++) {
                int64_t kase = cs[c];
                int64_t ngrp = plain_group(cn.stance, cn.pk);
                Pick got = pick(leaf->scope, "", ngrp, kase, src->defs);
                if (!got.has_atck_no && got.atck_sym[0]) { /* `atck_no = atck_no[no]`: a table of the function */
                    int64_t idx = util_add(util_add(kase, util_mul(3, cn.pk)), !strcmp(cn.stance, "crouch") ? 6 : 0);
                    char *item = indexed_attack(text, got.atck_sym, idx);
                    if (!item[0]) {
                        free(item);
                        item = indexed_attack(src->text, got.atck_sym, idx);
                    }
                    if (item[0]) {
                        free(got.atck_sym);
                        got.atck_sym = item;
                        got.has_atck_no = num_or_sym(item, src->defs, &got.atck_no);
                    } else {
                        free(item);
                    }
                }
                if (got.group != ngrp || got.anim != kase) {
                    char *lh = leaf_height(leaf);
                    cmd_add(&cx, fname, kase, cn.stance, cn.pk, keys, nkeys, &got, "", lh, true);
                    free(lh);
                }
                free(got.atck_sym);
            }
        }
        leaves_free(&lv);
        free(body);
    }
    smap_free(&cx.seen);
    return out;
}

void frame_data_command_normals_free(FdCommandNormalVec *v)
{
    for (size_t i = 0; i < v->n; i++) {
        FdCommandNormal *c = &v->v[i];
        free(c->command);
        free(c->name);
        free(c->func);
        free(c->atck_sym);
        free(c->chain_tbl);
        free(c->condition);
    }
    VEC_FREE(v);
}

char *frame_data_command_normal_button(const FdCommandNormal *c)
{
    char btn[3];
    button_of(c->kase, c->pk, btn);
    return util_xstrdup(btn);
}

char *frame_data_command_normal_state(const FdCommandNormal *c)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%lld:%lld", (long long)c->group, (long long)c->anim);
    return sb_take(&sb);
}

/* ---- extra throws ---- */

/* _throw_buttons(body) */
static const char *throw_buttons(const char *body)
{
    if (re_has(RE_THROW_HP, body)) return "HP";
    if (re_has(RE_THROW_HK, body)) return "HK";
    bool kick = re_has(RE_THROW_KICK, body);
    bool punch = re_has(RE_THROW_PUNCH, body);
    return kick && punch ? "HP/HK" : kick ? "HK" : punch ? "HP" : "";
}

FdExtraThrowVec frame_data_extract_extra_throws(const char *root, int64_t char_id)
{
    FdExtraThrowVec out = {0};
    char rel[64];
    snprintf(rel, sizeof rel, "src/s_pl%02llx.c", (long long)char_id);
    char *p = util_path_join(root, rel);
    bool exists = util_file_exists(p);
    free(p);
    if (!exists) return out;
    const NmlSource *src = nml_source(root, char_id);
    /* The Python reads the file again and strips its comments: that is src.text. */
    McCommandInfoVec infos = move_catalog_parse_command_infos(src->text, src->defs, &src->funcs);
    for (size_t i = 0; i < infos.n; i++) {
        const McCommandInfo *c = &infos.v[i];
        const char *ft = fn_text(src, c->func);
        if (strcmp(c->kind, "nml") || !ft || !strstr(ft, "pl_catch_ck") || strstr(ft, "pl_sp_type")) continue;
        if (!util_startswith(c->name, "com_catch") || !c->notation[0]) continue;
        FdExtraThrow t = {util_xstrdup(c->notation), "Command Throw", "command", util_xstrdup(c->func)};
        VEC_PUSH(&out, t);
    }
    move_catalog_command_infos_free(&infos);
    char cname[32];
    snprintf(cname, sizeof cname, "pl%02llx_catch_ck", (long long)char_id);
    const char *text = fn_text(src, cname);
    if (!text) return out;
    /* stances: a dict with the keys "air" and "crouch", in insertion order. */
    const char *skeys[2];
    char *svals[2];
    size_t ns = 0;
#define STANCE_SET(k, v)                                                    \
    do {                                                                    \
        size_t j_ = 0;                                                      \
        while (j_ < ns && strcmp(skeys[j_], (k))) j_++;                     \
        if (j_ < ns) free(svals[j_]);                                       \
        else skeys[ns++] = (k);                                             \
        svals[j_] = (v);                                                    \
    } while (0)
    PyReIter *it = pyre_finditer(RE(RE_STANCE_CASE, PYRE_S), text, 0, PYRE_END);
    PyReMatch *m;
    while ((m = pyre_iter_next(it))) {
        char *g1 = pyre_m_group(m, 1);
        const char *k = !strcmp(g1, "AIR") ? "air" : "crouch";
        free(g1);
        STANCE_SET(k, pyre_m_group(m, 2));
        pyre_match_free(m);
    }
    pyre_iter_free(it);
    PyReMatch *jmp = re_search(RE_CATCH_JMP, 0, text);
    if (jmp) {
        char *g = pyre_m_group(jmp, 1);
        StrList parts = util_py_split(g, ","), names = {0};
        for (size_t i = 0; i < parts.n; i++) {
            char *x = util_py_strip(parts.v[i]);
            if (x[0]) strlist_push(&names, x);
            free(x);
        }
        static const struct {
            size_t idx;
            const char *stance;
        } pairs[2] = {{1, "crouch"}, {2, "air"}};
        for (size_t k = 0; k < 2; k++) {
            size_t idx = pairs[k].idx;
            if (idx < names.n && fn_text(src, names.v[idx]) && strcmp(names.v[0], names.v[idx]))
                STANCE_SET(pairs[k].stance, util_xstrdup(fn_text(src, names.v[idx])));
        }
        strlist_free(&names);
        strlist_free(&parts);
        free(g);
        pyre_match_free(jmp);
    }
#undef STANCE_SET
    for (size_t s = 0; s < ns; s++) {
        const char *stance = skeys[s], *body = svals[s];
        if (!strstr(body, "pl_catch_ck")) continue;
        const char *keys[4];
        size_t nkeys = 0;
        for (size_t k = 0; k < 4; k++)
            if (re_has(KEY_RE[k], body) && !(!strcmp(stance, "crouch") && !strcmp(KEY_ORDER[k], "KEY_DOWN"))) keys[nkeys++] = KEY_ORDER[k];
        const char *pk = throw_buttons(body);
        if (!nkeys || !pk[0]) continue;
        char *digits = digits_of(!strcmp(stance, "crouch") ? "crouch" : "jump", keys, nkeys, false);
        StrBuf sb;
        sb_init(&sb);
        if (!strcmp(stance, "air")) sb_printf(&sb, "j.%s+%s", digits, pk);
        else sb_printf(&sb, "%s+%s", digits, pk);
        free(digits);
        FdExtraThrow t = {sb_take(&sb), !strcmp(stance, "air") ? "Air Throw" : "Crouching Throw", !strcmp(stance, "air") ? "air" : "crouch",
                          util_xstrdup(cname)};
        VEC_PUSH(&out, t);
    }
    for (size_t s = 0; s < ns; s++) free(svals[s]);
    return out;
}

void frame_data_extra_throws_free(FdExtraThrowVec *v)
{
    for (size_t i = 0; i < v->n; i++) {
        free(v->v[i].command);
        free(v->v[i].func);
    }
    VEC_FREE(v);
}

/* ---- target combos ---- */

/* One entry of _case_info. */
typedef struct {
    int64_t kase;
    int64_t group, anim;
    char *atck_sym;
    bool has_atck_no;
    int64_t atck_no;
    char *tbl;
} CaseInfo;
typedef VEC(CaseInfo) CaseInfoVec;

static void case_info_free(CaseInfoVec *v)
{
    for (size_t i = 0; i < v->n; i++) {
        free(v->v[i].atck_sym);
        free(v->v[i].tbl);
    }
    VEC_FREE(v);
}

static const CaseInfo *case_info_get(const CaseInfoVec *v, int64_t kase)
{
    for (size_t i = 0; i < v->n; i++)
        if (v->v[i].kase == kase) return &v->v[i];
    return NULL;
}

/* _case_info(src, fname) */
static CaseInfoVec case_info(const NmlSource *src, const char *fname)
{
    CaseInfoVec out = {0};
    const char *text = fn_text(src, fname);
    if (!text) return out;
    int64_t fgrp = normal_func(fname)->group;
    CaseVec cases = switch_cases(text);
    for (size_t i = 0; i < cases.n; i++) {
        const char *block = cases.v[i].body;
        CaseInfo ci;
        memset(&ci, 0, sizeof ci);
        ci.kase = cases.v[i].kase;
        state_of(block, fgrp, ci.kase, src->defs, &ci.group, &ci.anim);
        PyReMatch *at = re_search(RE_ATCK_NO, 0, block), *tbl = re_search(RE_CHAIN_TBL, 0, block);
        ci.atck_sym = at ? pyre_m_group(at, 1) : util_xstrdup("");
        if (at) ci.has_atck_no = num_or_sym(ci.atck_sym, src->defs, &ci.atck_no);
        ci.tbl = tbl ? pyre_m_group(tbl, 1) : util_xstrdup("");
        pyre_match_free(at);
        pyre_match_free(tbl);
        VEC_PUSH(&out, ci); /* the switch's cases are distinct keys */
    }
    cases_free(&cases);
    return out;
}

/* _has_target(table) */
static bool has_target(const I64Vec *t)
{
    for (size_t i = 0; i < t->n; i++)
        if (t->v[i] >= 3) return true;
    return false;
}

typedef VEC(FdComboStep) StepVec;
typedef struct {
    int kind; /* 'P' or 'K' */
    int64_t val;
} Node;

typedef struct {
    const NmlSource *src;
    const CaseInfoVec *info[2]; /* P, K */
    StepVec path;
    VEC(Node) visited;
    VEC(StepVec) found;
} WalkCtx;

static StepVec steps_copy(const StepVec *s)
{
    StepVec r = {0};
    for (size_t i = 0; i < s->n; i++) {
        FdComboStep st = s->v[i];
        st.atck_sym = util_xstrdup(st.atck_sym);
        VEC_PUSH(&r, st);
    }
    return r;
}

/* extract_target_combos.walk(table, path, visited); path and visited are the context's, pushed and popped. */
static void combo_walk(WalkCtx *w, const char *table)
{
    bool moved = false;
    const I64Vec *t = table_get(w->src, table);
    for (size_t col = 0; col < t->n; col++) {
        int64_t val = t->v[col];
        if (val < 3) continue;
        int kind = col < 2 ? 'P' : 'K';
        const CaseInfo *ci = case_info_get(w->info[kind == 'P' ? 0 : 1], val);
        bool seen = false;
        for (size_t i = 0; i < w->visited.n; i++)
            if (w->visited.v[i].kind == kind && w->visited.v[i].val == val) seen = true;
        if (!ci || seen) continue;
        moved = true;
        if (col >= 4) util_die("IndexError: tuple index out of range (_COLS[%zu])", col);
        FdComboStep st = {COLS[col], ci->group, ci->anim, ci->has_atck_no, ci->atck_no, ci->atck_sym};
        VEC_PUSH(&w->path, st);
        Node nd = {kind, val};
        VEC_PUSH(&w->visited, nd);
        combo_walk(w, ci->tbl);
        w->path.n--;
        w->visited.n--;
    }
    if (!moved && w->path.n) {
        StepVec copy = steps_copy(&w->path);
        VEC_PUSH(&w->found, copy);
    }
}

typedef struct {
    char *label, *table, *func;
    int64_t grp, anim;
    bool has_atck;
    int64_t atck;
} Starter;

FdTargetComboVec frame_data_extract_target_combos(const char *root, int64_t char_id, const FdCommandNormalVec *commands)
{
    FdTargetComboVec combos = {0};
    const NmlSource *src = nml_source(root, char_id);
    if (!src) return combos;
    CaseInfoVec info_p = case_info(src, "stand_punch"), info_k = case_info(src, "stand_kick");
    VEC(Starter) starters = {0};
    FdCommandNormalVec own = {0};
    if (!commands) {
        own = frame_data_extract_command_normals(root, char_id);
        commands = &own;
    }
    for (size_t i = 0; i < commands->n; i++) {
        const FdCommandNormal *cn = &commands->v[i];
        if (cn->chain_tbl[0] && has_target(table_get(src, cn->chain_tbl))) {
            Starter s = {util_xstrdup(cn->command), util_xstrdup(cn->chain_tbl), util_xstrdup(cn->func), cn->group, cn->anim, cn->has_atck_no,
                         cn->atck_no};
            VEC_PUSH(&starters, s);
        }
    }
    frame_data_command_normals_free(&own);
    static const char *const FNAMES[4] = {"stand_punch", "stand_kick", "crouch_punch", "crouch_kick"};
    for (size_t f = 0; f < 4; f++) {
        const char *fname = FNAMES[f];
        const char *text = fn_text(src, fname);
        if (!text) continue;
        CaseVec cases = switch_cases(text);
        for (size_t i = 0; i < cases.n; i++) {
            int64_t kase = cases.v[i].kase;
            if (kase > 2) continue;
            char *plain = pyre_sub(RE(RE_PLAIN_LEVER, PYRE_S), "", cases.v[i].body, 0);
            PyReMatch *tbl = re_search(RE_CHAIN_TBL, 0, plain);
            if (tbl) {
                char *tname = pyre_m_group(tbl, 1);
                if (has_target(table_get(src, tname))) {
                    const NormalFunc *nf = normal_func(fname);
                    char btn[3];
                    button_of(kase, nf->pk, btn);
                    Starter s = {cat3(util_startswith(fname, "stand") ? "" : "2", btn, ""), tname, util_xstrdup(fname), nf->group, kase, false, 0};
                    VEC_PUSH(&starters, s);
                } else {
                    free(tname);
                }
                pyre_match_free(tbl);
            }
            free(plain);
        }
        cases_free(&cases);
    }
    for (size_t i = 0; i < starters.n; i++) {
        const Starter *s = &starters.v[i];
        WalkCtx w;
        memset(&w, 0, sizeof w);
        w.src = src;
        w.info[0] = &info_p;
        w.info[1] = &info_k;
        combo_walk(&w, s->table);
        for (size_t k = 0; k < w.found.n; k++) {
            char *head = s->label[0] >= '0' && s->label[0] <= '9' ? util_replace(s->label, "+", "") : util_xstrdup(s->label);
            StrBuf sb;
            sb_init(&sb);
            sb_puts(&sb, head);
            for (size_t j = 0; j < w.found.v[k].n; j++) sb_printf(&sb, ", %s", w.found.v[k].v[j].button);
            free(head);
            FdTargetCombo tc;
            memset(&tc, 0, sizeof tc);
            tc.starter = util_xstrdup(s->label);
            tc.notation = sb_take(&sb);
            tc.starter_func = util_xstrdup(s->func);
            tc.steps.v = w.found.v[k].v;
            tc.steps.n = w.found.v[k].n;
            tc.steps.cap = w.found.v[k].cap;
            tc.start_group = s->grp;
            tc.start_anim = s->anim;
            tc.has_start_atck = s->has_atck;
            tc.start_atck = s->atck;
            VEC_PUSH(&combos, tc);
        }
        VEC_FREE(&w.found);
        VEC_FREE(&w.path);
        VEC_FREE(&w.visited);
    }
    for (size_t i = 0; i < starters.n; i++) {
        free(starters.v[i].label);
        free(starters.v[i].table);
        free(starters.v[i].func);
    }
    VEC_FREE(&starters);
    case_info_free(&info_p);
    case_info_free(&info_k);
    return combos;
}

void frame_data_target_combos_free(FdTargetComboVec *v)
{
    for (size_t i = 0; i < v->n; i++) {
        FdTargetCombo *c = &v->v[i];
        free(c->starter);
        free(c->notation);
        free(c->starter_func);
        for (size_t j = 0; j < c->steps.n; j++) free(c->steps.v[j].atck_sym);
        VEC_FREE(&c->steps);
    }
    VEC_FREE(v);
}

void frame_data_target_combo_last(const FdTargetCombo *c, int64_t *group, int64_t *anim, bool *has_atck, int64_t *atck)
{
    if (c->steps.n) {
        const FdComboStep *s = &c->steps.v[c->steps.n - 1];
        *group = s->group;
        *anim = s->anim;
        *has_atck = s->has_atck_no;
        *atck = s->atck_no;
        return;
    }
    *group = c->start_group;
    *anim = c->start_anim;
    *has_atck = c->has_start_atck;
    *atck = c->start_atck;
}
