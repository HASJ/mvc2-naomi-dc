/* Fixed cases for tests/test_routine_run.c, taken from the literals of tools/move_editor/test_routine_run.py and verified
 * under the core hooks (RR2). Tests that require routine_run_float or routine_run_effects are left to FL and FX. */

typedef struct {
    const char *cond;
    int32_t want_total;
} RrTimerFormCase;

static const RrTimerFormCase RR_TIMER_FORMS[] = {
    {"!--pl_w->timer0", 5},
    {"--pl_w->timer0 <= 0", 5},
    {"--pl_w->timer0 == 0", 5},
    {"!pl_w->timer0--", 6},
    {"--pl_w->timer0 < 0", 6},
};

typedef struct {
    const char *name;
    const char *src;
    const char *entry;
    const char *want_log_sub; /* NULL if no log substring check */
} RrSynthNoneCase;

static const RrSynthNoneCase RR_SYNTH_NONE[] = {
    {"mystery_call",
     "static void sp_b( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n\tmystery_call( pl_w ) ;\n}\n",
     "sp_b", "mystery_call"},
    {"unknown_branch",
     "static void sp_c( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
     "\tif( pl_w->catch_flag ) pl_stand_ret( pl_w ) ;\n}\n",
     "sp_c", NULL},
    {"never_ends",
     "static void sp_d( PLAYER_WORK *pl_w )\n{\n\tif( !pl_w->routine_2 ){ pl_w->routine_2 ++ ; "
     "pl_char_set( pl_w, Char_Special, 0 ) ; }\n}\n",
     "sp_d", NULL},
    {"float_branch",
     "static void sp_e( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
     "\tif( pl_w->pos.x > 0.0f ) pl_stand_ret( pl_w ) ;\n}\n",
     "sp_e", "float"},
    {"unreadable_routine",
     "static void sp_u( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
     "\tif( pl_w->catch_flag ) pl_w->timer0 = 1 ;\n\tif( pl_w->timer0 ) pl_stand_ret( pl_w ) ;\n}\n",
     "sp_u", NULL},
};

typedef struct {
    const char *name;
    const char *main_body;
    int has_main;
    int want_ok;
    int32_t want_total;
    const char *want_log_sub;
} RrMainCase;

static const RrMainCase RR_MAIN_CASES[] = {
    {"without_main", "", 0, 1, 5, NULL},
    {"button_rule", "\tif( pl_w->routine_2 ){ if( pl_w->pl_sw_now & KEY_KICK ) pl_w->sub_no = 1 ; else pl_w->sub_no = 0 ; }",
     1, 1, 1, NULL},
    {"branch_agree", "\tif( pl_w->routine_2 ){ pl_w->sub_no = 1 ; if( pl_w->catch_flag & 1 ) pl_w->sub_no = 1 ; }", 1, 1, 5,
     NULL},
    {"branch_differ", "\tif( pl_w->routine_2 ){ if( pl_w->catch_flag ) pl_w->sub_no = 0 ; }", 1, 0, 0, "sub_no"},
    {"unreadable_main", "\tmystery_call( pl_w ) ;\n\tpl_w->sub_no = 1 ;", 1, 0, 0, NULL},
    /* MainPathTests */
    {"and_both_sides", "\tif( pl_w->routine_2 && pl_w->catch_flag ) pl_w->sub_no = 1 ;", 1, 1, 5, NULL},
    {"or_two_values", "\tif( pl_w->routine_2 && ( pl_w->wall_flag || pl_w->catch_flag ) ) pl_w->sub_no = 0 ;", 1, 0, 0, NULL},
    {"unchanged_field_kept", "\tif( pl_w->catch_flag ){ pl_w->dmg_flag = 0 ; pl_w->sub_no = 1 ; }", 1, 1, 5, NULL},
    {"path_ends_move", "\tif( pl_w->routine_2 && pl_w->catch_flag ){ pl_w->sub_no = 0 ; pl_stand_ret( pl_w ) ; }", 1, 0, 0,
     NULL},
};

typedef struct {
    int char_id;
    const char *entry;
    int has_level;
    int64_t level;
    int8_t airborne;
    int has_freeze;
    int64_t freeze;
    int has_facing;
    int64_t facing;
    const char *main_fn;
    int has_sp_type;
    int64_t sp_type;
    int presses;
    int has_act_st;
    int64_t act_st;
    int has_r2;
    int64_t r2;
    int want_ok;
    int32_t want_total;
    int check_timing;
    int64_t want_st, want_act, want_hits, want_rec;
    const char *want_log_sub;
    const char *forbid_log_sub;
} RrRealRunCase;

static const RrRealRunCase RR_REAL_RUNS[] = {
    /* GravityFieldTests */
    {0x2C, "sp_field", 1, 0, -1, 0, 0, 0, 0, NULL, 0, 0, 0, 0, 0, 0, 0, 1, 61, 0, 0, 0, 0, 0, NULL, NULL},
    {0x2C, "sp_field", 1, 1, -1, 0, 0, 0, 0, NULL, 0, 0, 0, 0, 0, 0, 0, 1, 57, 0, 0, 0, 0, 0, NULL, NULL},
    /* NoneTests.test_a_local_member_another_file_writes_reads_none */
    {0x2C, "sp_grav", 1, 0, 0, 0, 0, 0, 0, NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, "grav_end", NULL},
    /* ShotWriteTests.test_rafale_cannon_reads_the_cg_type_its_hand_clears */
    {0x13, "sp_rafale", 1, 0, 0, 0, 0, 1, 1, "pl13_main", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, "rafale_shot", NULL},
    /* Task43dShapeTests.test_juggernaut_punch_and_quake_read_lw */
    {0x29, "sp_punch", 1, 1, 0, 0, 0, 1, 1, "pl29_main", 1, 3, 0, 1, 21, 1, 0, 1, 93, 0, 0, 0, 0, 0, NULL, NULL},
    {0x29, "sp_quake", 1, 1, 0, 0, 0, 1, 1, "pl29_main", 1, 0, 0, 1, 21, 1, 0, 1, 79, 0, 0, 0, 0, 0, NULL, NULL},
    /* Task43dShapeTests.test_chun_li_hyakuretsukyaku_mashed_gives_none */
    {0x1B, "sp_hyakuretsu", 1, 0, 0, 0, 0, 1, 1, "pl1b_main", 1, 6, 1, 1, 21, 1, 0, 0, 0, 0, 0, 0, 0, 0, "presses buttons", NULL},
    /* Round9RunTests core-stage portions: 24:sp_shaft mashed, 37:sp_cyclone, 12:sp_black, 02:sp_crossfire, 12:sp_engetsu */
    {0x24, "sp_shaft", 0, 0, 0, 1, 45, 1, 1, "pl24_main", 1, 14, 1, 1, 29, 1, 0, 0, 0, 0, 0, 0, 0, 0, "presses buttons", NULL},
    {0x37, "sp_cyclone", 1, 0, 0, 1, 45, 1, 1, "pl37_main", 1, 4, 0, 1, 29, 1, 0, 1, 103, 1, 26, 49, 49, 28, NULL, NULL},
    {0x12, "sp_black", 0, 0, 0, 1, 45, 1, 1, "pl12_main", 1, 8, 0, 1, 29, 1, 0, 1, 46, 0, 0, 0, 0, 0, NULL, NULL},
    {0x02, "sp_crossfire", 1, 0, 1, 1, 45, 1, 1, "pl02_main", 1, 7, 0, 1, 29, 1, 0, 0, 0, 0, 0, 0, 0, 0, NULL, "1839"},
    {0x12, "sp_engetsu", 0, 0, 0, 1, 45, 1, 1, "pl12_main", 1, 3, 0, 1, 29, 1, 0, 1, 134, 1, 16, 5, 3, 113, NULL, NULL},
};
