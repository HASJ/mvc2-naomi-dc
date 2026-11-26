/* Literals from InputNotationTests and the page-builder tests in test_movelists.py. */
static const InputCase inputs[] = {
    {"236+P", "LP", false, "236+LP", "236+LP"},
    {"623+P", "HP", false, "623+HP", "623+HP"},
    {"214+HK", "HK", false, NULL, "214+HK"},
    {"236+P", "*", true, "236+PP", NULL},
    {"421+any button", "LP", false, "421+LP", "421+LP"},
    {"623+any button", "HP", false, "623+HP", NULL},
    {"air 236+any button", "HK", false, "air 236+HK", NULL},
    {"421+any button", "*", false, "421+any", NULL},
};
static const AssistCase assists[] = {
    {0x00, "alpha", "Invuln:1-14F", NULL},
    {0x00, "beta", "Dmg:14", "Dmg:0"},
    {0x06, "alpha", "Dmg:10", "Dmg:16"},
    {0x06, "beta", "Invuln:1-7F", NULL},
    {0x0c, "alpha", "Dmg:12", NULL},
    {0x0c, "beta", "Invuln:1-10F", NULL},
    {0x0c, "beta", "Dmg:22", NULL},
    {0x30, "beta", "Dmg:16", "Dmg:0"},
    {0x30, "beta", "Launch", NULL},
};
static const char *const wall_children[] = {
    "Wall Punch", "Wall Kick (LK)", "Wall Kick (HK)", "Wall Slide Kick",
    "Wall Dash", "Wall Release", "Wall Climb Up/Down",
};
static const char *const sakura_ids[] = {
    "sp_hadou:LP", "sp_hadou@dark:LP", "sp_shouou@dark:HP", "sp_midare@dark:*", "sp_dshinkuu:*", "sp_shungoku:*",
};

static const PageTextCase command_pages[] = {
    {0x01, {"4+LP", "j.2HP", "3+HK", "360+P", NULL}, "720"},
    {0x02, {"[4]6+LP", "[2]8+LK", NULL}, NULL},
    {0x12, {"Byakkou Hou", "LP, HP, 4, LK, HK", "4+LP", "4+HP", "4HP, LP, HP, LK, HP", NULL}, NULL},
    {0x1e, {"6+HK", "LP, LP, 6, LK, HP", NULL}, NULL},
    {0x2e, {"j.8HP", NULL}, NULL},
};
static const MissingRowCase unread[] = {
    {0x08, {"sp_chouhatsu:*", NULL}},
    {0x23, {"sp_jburaiken:*", NULL}},
    {0x39, {"sp_slash:LP", "sp_slash:HP", NULL}},
    {0x1b, {"sp_shichisei:*", NULL}},
};
