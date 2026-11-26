/* Fixed test cases for tests/test_routine_run_effects.c. */

typedef struct RrxRealCase {
    int char_id;
    const char *entry;
    int level;
    int use_main;
    int has_facing;
    int facing;
    int8_t airborne;
    int32_t want_total;
    size_t want_nspawns;
    int32_t want_spawns[4];
    int want_has_shot_box;
    int32_t want_shot_box;
    int want_pending;
    size_t want_nresets;
    int want_has_shot_hits;
    size_t want_nshot_hits;
    int32_t want_hit0_tick;
    int64_t want_hit0_atck;
    int check_timing;
    int64_t want_st;
    int64_t want_rec;
} RrxRealCase;

static const RrxRealCase RRX_REAL_CASES[] = {
    /* DhalsimFlameTests */
    {0x25, "sp_frei", 0, 1, 1, 1, 0, 86, 1, {25, 0, 0, 0}, 1, 25, 0, 1, 1, 1, 25, 69, 1, 25, 61},
    {0x25, "sp_frei", 1, 1, 1, 1, 0, 138, 1, {31, 0, 0, 0}, 1, 31, 0, 1, 1, 3, 31, 79, 1, 31, 107},
    {0x25, "sp_brast", 0, 1, 1, 1, 0, 66, 1, {15, 0, 0, 0}, 1, 15, 0, 1, 1, 1, 15, 70, 1, 15, 51},
    {0x25, "sp_brast", 1, 1, 1, 1, 0, 119, 1, {19, 0, 0, 0}, 1, 19, 0, 1, 1, 4, 19, 80, 1, 19, 100},
    /* ProtonCannonTests */
    {0x2E, "sp_proton", 0, 1, 1, 1, 0, 229, 3, {2, 52, 182, 0}, 1, 29, 0, 1, 0, 0, 0, 0, 0, 0, 0},
    {0x33, "sp_proton", 0, 1, 1, 1, 0, 214, 3, {2, 37, 167, 0}, 1, 14, 0, 1, 0, 0, 0, 0, 0, 0, 0},
    /* Round9RunTests.test_item6 (FX portion: Magneto Magnetic Field LP/HP) */
    {0x26, "sp_field", 0, 0, 0, 0, -1, 50, 1, {5, 0, 0, 0}, 1, 45, 0, 1, 0, 0, 0, 0, 0, 0, 0},
    {0x26, "sp_field", 1, 0, 0, 0, -1, 50, 1, {5, 0, 0, 0}, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0},
};

typedef struct RrxAnchorCase {
    const char *text;
    int want;
} RrxAnchorCase;

static const RrxAnchorCase RRX_ANCHOR_CASES[] = {
    {"ew->pos.x = ew->master_w->pos.x ; ew->spd.x = 4.0f ;", 0},
    {"ew->pos.x += ew->spd.x ;", 0},
    {"ew->pos.x += DOT_X( 200.0f ) ;", 0},
    {"ew->pos.x = ew->master_w->pos.x ; ew->pos.x += DOT_X( 128.0f ) ;", 1},
    {"ew->pos.x = ew->master_w->pos.x ; ew->pos.x -= DOT_X( 64 ) ;", 1},
    {"ew->pos.x = ew->master_w->pos.x ; ew->pos.x += DOT_X( 128.5f ) ;", 0},
};
