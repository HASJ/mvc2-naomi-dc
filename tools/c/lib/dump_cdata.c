/* The cdata dump. It writes cdata/constants.txt (the tables and scalars of constants.c) here, and the data reader's files
 * cdata/charXX.txt, cdata/global.txt and cdata/savers.txt in dump_cdata_chars.c. The Python sides are
 * handoff/py/reader_dump_constants.py and handoff/py/reader_dump_cdata.py. Both write \n line ends.
 *
 * cdata/constants.txt is plain text, one item per line:
 *
 *   # <header>
 *   CHARACTERS 59                  a table: its name and its length, then one indented row per item
 *     <id> "<name>" "<sym>"        in the order of the Python table, strings in double quotes
 *   CHAR_BY_ID 59                  a dict: the rows come in its iteration order, each value read back
 *     <key> ...                    through the lookup by key
 *     missing: none                a key the dict does not hold, looked up: "none" or "present"
 *   WEIGHT_TBL 59                  an int list: one indented line of values
 *   BACK_STEP_TBL 5                rows "  <length>: <values>"
 *   scalars                        "  NAME value", doubles as %.6f
 *
 * The data reader's files (charXX.txt for each character in lower-case hex, --chars narrows the set) hold lines of
 * `<label> = <value>` or `<label>: <header>`, indented by two spaces per level:
 *   scalars    int as %d, str as "..." with \\ \" \n \r \t escaped and every other byte outside 0x20 to 0x7e as \xNN (a
 *              UTF-8 character shows as its bytes), float as %.17g, None as None, bool as True or False, Path as
 *              P"<path relative to the root, with />"
 *   inline     a dataclass whose fields are all scalars: Name(field=value, ...) in field order; a list or tuple of
 *              scalars (an empty one too): [a, b] or (a, b)
 *   expanded   any other dataclass: `label: Name`, then one child per field with the label `.field`; a list:
 *              `label: list[n]` with the children `[i]`; a dict: `label: dict[n]` in insertion order with the children
 *              `[key]` (int as %d, str quoted, a tuple as (a, b)). An empty list of non-scalars is inline as [].
 * charXX.txt, in this order:
 *   # cdata/charXX.txt
 *   pl_def.atck_names, pl_def.sp_names, pl_def.defs    the three dicts of parse_pl_def_h
 *   data                                               load_character, every CharSourceData field in field order
 *   fb_users[i], hb_users[i]                           count_frame_box_users and count_hit_box_users for every index
 *   bin.char, bin.frame_box, bin.hit_box, bin.hit_data = len=<n> fnv=<fnv1a64, 16 hex digits>   the four compile functions;
 *                                                      each buffer is also written to <out>/../tmp/cdata-<py|c>/XX_<name>.bin
 *   chain_tables                                       parse_chain_tables
 *   alloc.index, alloc.hit_boxes_len, alloc.item       allocate_hit_box(fresh load), then
 *   clone.index, clone.frame_boxes_len, clone.item     clone_frame_box(fresh load, 0)
 * global.txt: atck_gauge.vals and .line, bounce_rules, cancel_rules, the C_CONSTANTS with their eval_c_int values,
 * eval[expr] and eval_extra[expr] for a fixed expression list (`error` where the Python raises ValueError), ints[v] with
 * to_s8, to_u8 and to_s16, strip[text] and split[text] for fixed samples.
 * savers.txt: each side copies the top-level files of data/, src/ and include/ into <out>/../tmp/tree-<py|c>, loads every
 * character from that copy, runs save_hit_c, save_frame_box_c, save_hit_dt_c and save_char_c (one line each with the path
 * returned), then save_atck_gauge_tbl([3, 7, 9, 9]), save_bounce_rules (first height 1.25), save_cancel_rules (first flags
 * xor 1) and save_whiff_gauge_entry (first entry of characters 00, 1c and 28, amount plus 1), each with its result. The two
 * trees are then compared by the caller.
 */
#include "dump.h"
#include "dump_cdata.h"

#include <stdio.h>
#include <string.h>

#include "constants.h"
#include "pyfloat.h"
#include "util.h"

static void dump_int_list(StrBuf *o, const char *name, const int *v, size_t n)
{
    sb_printf(o, "%s %zu\n ", name, n);
    for (size_t i = 0; i < n; i++) sb_printf(o, " %d", v[i]);
    sb_putc(o, '\n');
}

static void dump_id_names(StrBuf *o, const char *name, const ConstIdName *tbl, size_t n, const char *(*lookup)(int64_t), int missing)
{
    sb_printf(o, "%s %zu\n", name, n);
    for (size_t i = 0; i < n; i++) sb_printf(o, "  %d \"%s\"\n", tbl[i].id, lookup(tbl[i].id));
    sb_printf(o, "  missing: %s\n", lookup(missing) ? "present" : "none");
}

int dump_cdata(const DumpOpts *opts)
{
    StrBuf o;
    char *dir = util_path_join(opts->out_dir, "cdata");
    char *path;
    int rc = 0;
    sb_init(&o);
    sb_puts(&o, "# cdata/constants.txt: the tables of constants.py in iteration order, then the scalars\n");

    sb_printf(&o, "CHARACTERS %d\n", CONSTANTS_N_CHARACTERS);
    for (size_t i = 0; i < CONSTANTS_N_CHARACTERS; i++)
        sb_printf(&o, "  %d \"%s\" \"%s\"\n", constants_characters[i].id, constants_characters[i].name, constants_characters[i].sym);
    sb_printf(&o, "CHAR_BY_ID %d\n", CONSTANTS_N_CHARACTERS);
    for (size_t i = 0; i < CONSTANTS_N_CHARACTERS; i++) {
        const ConstChar *c = constants_char_by_id(constants_characters[i].id);
        sb_printf(&o, "  %d \"%s\" \"%s\"\n", constants_characters[i].id, c->name, c->sym);
    }
    sb_printf(&o, "  missing: %s\n", constants_char_by_id(999) ? "present" : "none");
    sb_printf(&o, "CHAR_SYM_TO_ID %d\n", CONSTANTS_N_CHARACTERS);
    for (size_t i = 0; i < CONSTANTS_N_CHARACTERS; i++) {
        int id = -1;
        constants_char_sym_to_id(constants_characters[i].sym, &id);
        sb_printf(&o, "  \"%s\" %d\n", constants_characters[i].sym, id);
    }
    sb_printf(&o, "  missing: %s\n", constants_char_sym_to_id("PL_NOBODY", NULL) ? "present" : "none");
    dump_int_list(&o, "WEIGHT_TBL", constants_weight_tbl, CONSTANTS_N_CHARACTERS);

    sb_printf(&o, "ANIM_GROUPS %d\n", CONSTANTS_N_ANIM_GROUPS);
    for (size_t i = 0; i < CONSTANTS_N_ANIM_GROUPS; i++)
        sb_printf(&o, "  %d \"%s\" \"%s\"\n", constants_anim_groups[i].id, constants_anim_groups[i].name, constants_anim_groups[i].desc);
    sb_printf(&o, "ANIM_GROUP_MAP %d\n", CONSTANTS_N_ANIM_GROUPS);
    for (size_t i = 0; i < CONSTANTS_N_ANIM_GROUPS; i++) {
        const ConstIdNameDesc *g = constants_anim_group_by_id(constants_anim_groups[i].id);
        sb_printf(&o, "  %d \"%s\" \"%s\"\n", constants_anim_groups[i].id, g->name, g->desc);
    }
    sb_printf(&o, "  missing: %s\n", constants_anim_group_by_id(99) ? "present" : "none");
    sb_printf(&o, "ANIM_GROUP_SYM_TO_ID %d\n", CONSTANTS_N_ANIM_GROUPS);
    for (size_t i = 0; i < CONSTANTS_N_ANIM_GROUPS; i++) {
        int g = -1;
        constants_anim_group_sym_to_id(constants_anim_groups[i].name, &g);
        sb_printf(&o, "  \"%s\" %d\n", constants_anim_groups[i].name, g);
    }
    sb_printf(&o, "  missing: %s\n", constants_anim_group_sym_to_id("Char_None", NULL) ? "present" : "none");
    sb_printf(&o, "TBL_SLUG_TO_GROUP %d\n", CONSTANTS_N_TBL_SLUGS);
    for (size_t i = 0; i < CONSTANTS_N_TBL_SLUGS; i++) {
        int g = -1;
        constants_tbl_slug_to_group(constants_tbl_slugs[i].slug, &g);
        sb_printf(&o, "  \"%s\" %d\n", constants_tbl_slugs[i].slug, g);
    }
    sb_printf(&o, "  missing: %s\n", constants_tbl_slug_to_group("none", NULL) ? "present" : "none");

    dump_id_names(&o, "STANDARD_ATCK_NAMES", constants_standard_atck_names, CONSTANTS_N_STANDARD_ATCK, constants_standard_atck_name, 18);
    sb_printf(&o, "ATCK_NAME_TO_ID %d\n", CONSTANTS_N_STANDARD_ATCK);
    for (size_t i = 0; i < CONSTANTS_N_STANDARD_ATCK; i++) {
        int id = -1;
        constants_atck_name_to_id(constants_standard_atck_names[i].name, &id);
        sb_printf(&o, "  \"%s\" %d\n", constants_standard_atck_names[i].name, id);
    }
    sb_printf(&o, "  missing: %s\n", constants_atck_name_to_id("ATCK_NONE", NULL) ? "present" : "none");
    sb_printf(&o, "NORMAL_ANIM_TO_ATCK %d\n", CONSTANTS_N_NORMAL_ANIMS);
    for (size_t i = 0; i < CONSTANTS_N_NORMAL_ANIMS; i++) {
        const ConstNormalAnim *n = constants_normal_anim_to_atck(constants_normal_anims[i].group, constants_normal_anims[i].anim_idx);
        sb_printf(&o, "  %d %d %d \"%s\"\n", constants_normal_anims[i].group, constants_normal_anims[i].anim_idx, n->atck_no, n->name);
    }
    sb_printf(&o, "  missing: %s\n", constants_normal_anim_to_atck(7, 3) ? "present" : "none");
    sb_printf(&o, "DM_TYPE_NAMES %d\n", CONSTANTS_N_DM_TYPES);
    for (size_t i = 0; i < CONSTANTS_N_DM_TYPES; i++) {
        const ConstIdNameDesc *d = constants_dm_type(constants_dm_types[i].id);
        sb_printf(&o, "  %d \"%s\" \"%s\"\n", constants_dm_types[i].id, d->name, d->desc);
    }
    sb_printf(&o, "  missing: %s\n", constants_dm_type(22) ? "present" : "none");
    dump_id_names(&o, "ELEMENT_NAMES", constants_elements, CONSTANTS_N_ELEMENTS, constants_element_name, 8);
    dump_id_names(&o, "GUARD_TYPE_NAMES", constants_guard_types, CONSTANTS_N_GUARD_TYPES, constants_guard_type_name, 1);
    dump_id_names(&o, "STRENGTH_LEVEL_NAMES", constants_strength_levels, CONSTANTS_N_STRENGTH_LEVELS, constants_strength_level_name, 0x50);
    dump_id_names(&o, "HIT_MARK_NAMES", constants_hit_marks, CONSTANTS_N_HIT_MARKS, constants_hit_mark_name, 6);
    dump_id_names(&o, "HIT_SE_NAMES", constants_hit_ses, CONSTANTS_N_HIT_SES, constants_hit_se_name, 1);
    sb_printf(&o, "BOUNCE_PROP_NAMES %d\n", CONSTANTS_N_BOUNCE_PROPS);
    for (size_t i = 0; i < CONSTANTS_N_BOUNCE_PROPS; i++)
        sb_printf(&o, "  %d \"%s\" \"%s\"\n", constants_bounce_props[i].id, constants_bounce_props[i].name, constants_bounce_props[i].desc);
    dump_int_list(&o, "DM_POW_TBL", constants_dm_pow_tbl, CONSTANTS_N_POW);
    dump_int_list(&o, "BACK_SPD_TBL", constants_back_spd_tbl, CONSTANTS_N_POW);
    sb_printf(&o, "BACK_STEP_TBL %d\n", CONSTANTS_N_BACK_STEP);
    for (size_t r = 0; r < CONSTANTS_N_BACK_STEP; r++) {
        sb_printf(&o, "  %d:", constants_back_step_tbl[r].n);
        for (int i = 0; i < constants_back_step_tbl[r].n; i++) sb_printf(&o, " %d", constants_back_step_tbl[r].v[i]);
        sb_putc(&o, '\n');
    }

    sb_puts(&o, "scalars\n");
    sb_puts(&o, "  DOT_X_SCALE ");
    pyfloat_percent_sb(&o, CONST_DOT_X_SCALE, "%.6f");
    sb_puts(&o, "\n  DOT_Y_SCALE ");
    pyfloat_percent_sb(&o, CONST_DOT_Y_SCALE, "%.6f");
    sb_putc(&o, '\n');
#define SCALAR(name) sb_printf(&o, "  %s %d\n", #name, CONST_##name)
    SCALAR(PUSH_BOX_BASE);
    SCALAR(BOX_MASK);
    SCALAR(ZU);
    SCALAR(BU_O);
    SCALAR(AS);
    SCALAR(DM_NO_MASK);
    SCALAR(FLY_SCREEN);
    SCALAR(NO_VEC);
    SCALAR(NO_ZU);
    SCALAR(A_GUARD_MASK);
    SCALAR(A_NOM);
    SCALAR(A_HI);
    SCALAR(A_LO);
    SCALAR(A_GUARD_NG);
    SCALAR(A_SPECIAL);
    SCALAR(A_HYPER);
    SCALAR(A_CLS_40);
    SCALAR(A_CLS_80);
    SCALAR(K_ELEM_MASK);
    SCALAR(K_BACK_MAX);
    SCALAR(K_LV_MASK);
    SCALAR(K_LOW);
    SCALAR(K_S);
    SCALAR(K_M);
    SCALAR(K_L);
    SCALAR(K_LS);
    SCALAR(K_LM);
    SCALAR(K_LL);
    SCALAR(NO_CHIP);
    SCALAR(NO_WEIGHT);
    SCALAR(NO_SCALE);
    SCALAR(NO_COMBO);
    SCALAR(NO_KO);
    SCALAR(BLACK_COMBO);
    SCALAR(AERIAL_FINISH);
    SCALAR(END_OF_DATA);
    SCALAR(ATK);
    SCALAR(ATE);
    SCALAR(CG_ATCK_NG);
    SCALAR(CSE);
#undef SCALAR

    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    path = util_path_join(dir, "constants.txt");
    if (!util_write_bytes(path, o.s, o.len)) {
        fprintf(stderr, "cannot write %s\n", path);
        rc = 1;
    }
    free(path);
    free(dir);
    sb_free(&o);
    if (rc == 0) rc = dump_cdata_chars(opts);
    return rc;
}
