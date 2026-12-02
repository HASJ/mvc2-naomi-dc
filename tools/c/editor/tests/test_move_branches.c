/* Suite move_branches: a move whose catalog move plays a ground and an air version is split in the tree into a Ground and
 * an Air branch, each with a strip of its own states in play order (state_groups_split_branches, app_open_tree_branch,
 * the branch rows of move_tree_view). Morrigan's Darkness Illusion and Shadow Blade are split; Ken keeps his air
 * versions as moves of their own, so none of his entries is. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "app_test.h"
#include "move_tree_view.h"
#include "state_groups.h"
#include "test.h"
#include "tkc.h"
#include "util.h"

void suite_move_branches(void);

#define OPEN(app, char_id)                                                                                               \
    App *app = app_test_shared_get(char_id);                                                                             \
    CHECK(app != NULL);                                                                                                  \
    if (!app) return;                                                                                                    \
    Tkc *tk = app->tk;                                                                                                   \
    (void)tk

/* The move entry named `name` exactly, NULL for none. */
static const SgEntry *entry_named(const App *app, const char *name)
{
    const SgTree *t = app->sg_tree;
    for (size_t f = 0; t && f < t->folders.n; f++)
        for (size_t i = 0; i < t->folders.v[f]->entries.n; i++) {
            const SgEntry *e = t->folders.v[f]->entries.v[i];
            if (!strcmp(e->kind, "move") && e->name && !strcmp(e->name, name)) return e;
        }
    return NULL;
}

static bool members_have(const SgItem *b, int64_t group, int64_t anim)
{
    for (size_t i = 0; b && i < b->n_members; i++)
        if (b->members[i]->ref[0] == group && b->members[i]->ref[1] == anim) return true;
    return false;
}

static bool strip_has(const App *app, int64_t group, int64_t anim)
{
    for (size_t i = 0; i < app->strip_states.n; i++)
        if (app->strip_states.v[i].group == group && app->strip_states.v[i].anim == anim) return true;
    return false;
}

static char *selected_iid(App *app)
{
    TKC(app->tk, move_tree_view_view(app->move_tree), "selection");
    StrList sel = tkc_result_list(app->tk);
    char *out = sel.n ? util_xstrdup(sel.v[0]) : NULL;
    strlist_free(&sel);
    return out;
}

/* Darkness Illusion: one entry, two branches. The Ground strip is the ground version (start-up 22:05 to the shared
 * finish), the Air strip starts with the aerial start-up 22:14; neither holds a state of the other version only. A pick of
 * a branch row opens that strip, and the highlight stays on that row. */
static void test_darkness_illusion_splits_into_a_ground_and_an_air_strip(void)
{
    OPEN(app, 0x03);
    app_populate_move_tree(app);
    const SgEntry *e = entry_named(app, "Darkness Illusion");
    CHECK(e != NULL);
    if (!e) {
        app_test_shared_end();
        return;
    }
    CHECK(state_groups_entry_split(e));
    const SgItem *g = state_groups_entry_branch(e, SG_BRANCH_GROUND), *a = state_groups_entry_branch(e, SG_BRANCH_AIR);
    CHECK(g != NULL && a != NULL);
    if (!g || !a) {
        app_test_shared_end();
        return;
    }
    CHECK_STR_EQ(g->name, "Ground");
    CHECK_STR_EQ(a->name, "Air");
    /* Ground: 22:05 start-up ... 22:13 on hit ... 22:20; Air: 22:14 aerial start-up first */
    CHECK(g->n_members > 0 && g->members[0]->ref[0] == 22 && g->members[0]->ref[1] == 5);
    CHECK(a->n_members > 0 && a->members[0]->ref[0] == 22 && a->members[0]->ref[1] == 14);
    CHECK(g->n_members > 0 && g->members[g->n_members - 1]->ref[0] == 22 && g->members[g->n_members - 1]->ref[1] == 20);
    CHECK(members_have(g, 22, 13));
    static const int ground_only[] = {5, 6, 15, 10, 16, 13, 17, 18};
    static const int air_only[] = {14, 7, 21, 22, 23, 24};
    for (size_t i = 0; i < sizeof ground_only / sizeof *ground_only; i++) {
        CHECK(members_have(g, 22, ground_only[i]));
        CHECK(!members_have(a, 22, ground_only[i]));
    }
    for (size_t i = 0; i < sizeof air_only / sizeof *air_only; i++) {
        CHECK(members_have(a, 22, air_only[i]));
        CHECK(!members_have(g, 22, air_only[i]));
    }
    /* the shared finish is in both */
    CHECK(members_have(g, 22, 19) && members_have(a, 22, 19));

    /* the editor: each branch opens its own strip on its first state */
    CHECK(app_open_tree_branch(app, e, SG_BRANCH_AIR, false));
    CHECK_INT_EQ(app->strip_branch, SG_BRANCH_AIR);
    CHECK(app->strip_states.n > 0 && app->strip_states.v[0].group == 22 && app->strip_states.v[0].anim == 14);
    CHECK(app->current_action && app->current_action->group == 22 && app->current_action->anim_idx == 14);
    CHECK_INT_EQ(app->current_frame_idx, 0);
    for (size_t i = 0; i < sizeof ground_only / sizeof *ground_only; i++) CHECK(!strip_has(app, 22, ground_only[i]));
    /* a state of both versions keeps the strip that is open */
    CHECK(app_jump_to_state(app, 22, 19, false));
    CHECK_INT_EQ(app->strip_branch, SG_BRANCH_AIR);
    CHECK(strip_has(app, 22, 14));

    CHECK(app_open_tree_branch(app, e, SG_BRANCH_GROUND, false));
    CHECK_INT_EQ(app->strip_branch, SG_BRANCH_GROUND);
    CHECK(app->strip_states.n > 0 && app->strip_states.v[0].group == 22 && app->strip_states.v[0].anim == 5);
    for (size_t i = 0; i < sizeof air_only / sizeof *air_only; i++) CHECK(!strip_has(app, 22, air_only[i]));
    /* a state of the air version only moves the strip to the Air branch */
    CHECK(app_jump_to_state(app, 22, 7, false));
    CHECK_INT_EQ(app->strip_branch, SG_BRANCH_AIR);
    CHECK(!strip_has(app, 22, 5));

    /* the tree: the entry row has a Ground and an Air row, a pick of the Air row opens its strip and stays highlighted */
    MoveTreeView *mt = app->move_tree;
    const char *gid = mt ? move_tree_view_find_branch(mt, e, SG_BRANCH_GROUND) : NULL;
    const char *aid = mt ? move_tree_view_find_branch(mt, e, SG_BRANCH_AIR) : NULL;
    CHECK(gid != NULL && aid != NULL);
    if (gid && aid) {
        const char *eid = move_tree_view_find(mt, e->key, NULL, NULL, NULL);
        CHECK(eid != NULL);
        if (eid) {
            TKC(tk, move_tree_view_view(mt), "parent", gid);
            CHECK_STR_EQ(tkc_result(tk), eid);
        }
        char *pick = util_xstrdup(gid);
        move_tree_view_pick(mt, pick);
        free(pick);
        tkc_update(tk);
        CHECK_INT_EQ(app->strip_branch, SG_BRANCH_GROUND);
        pick = util_xstrdup(move_tree_view_find_branch(app->move_tree, e, SG_BRANCH_AIR));
        move_tree_view_pick(app->move_tree, pick);
        tkc_update(tk);
        CHECK_INT_EQ(app->strip_branch, SG_BRANCH_AIR);
        CHECK(app->current_action && app->current_action->group == 22 && app->current_action->anim_idx == 14);
        app_sync_tree_highlight(app);
        char *sel = selected_iid(app);
        CHECK(sel && !strcmp(sel, pick));
        free(sel);
        /* goto of a state of the Ground branch only selects the Ground row */
        const SgItem *ground_state = g->members[0];
        CHECK(move_tree_view_goto(app->move_tree, e, ground_state));
        tkc_update(tk);
        sel = selected_iid(app);
        const char *gnow = move_tree_view_find_branch(app->move_tree, e, SG_BRANCH_GROUND);
        CHECK(sel && gnow && !strcmp(sel, gnow));
        free(sel);
        CHECK_INT_EQ(app->strip_branch, SG_BRANCH_GROUND);
        free(pick);
    }
    app_test_shared_end();
}

/* Shadow Blade has an air version (the jblade start-up 21:07 and 21:08): the entry has an Air branch with those states, the
 * Ground branch has the ground start-up 21:05 and 21:06, and the move and fall 21:09 and 21:10 are in both. */
static void test_shadow_blade_has_an_air_branch(void)
{
    OPEN(app, 0x03);
    app_populate_move_tree(app);
    const SgEntry *e = entry_named(app, "Shadow Blade");
    CHECK(e != NULL);
    const SgItem *g = e ? state_groups_entry_branch(e, SG_BRANCH_GROUND) : NULL;
    const SgItem *a = e ? state_groups_entry_branch(e, SG_BRANCH_AIR) : NULL;
    CHECK(g != NULL && a != NULL);
    if (g && a) {
        CHECK(a->n_members > 0 && a->members[0]->ref[0] == 21 && a->members[0]->ref[1] == 7);
        CHECK(members_have(a, 21, 8) && members_have(a, 21, 9) && members_have(a, 21, 10));
        CHECK(!members_have(a, 21, 5) && !members_have(a, 21, 6));
        CHECK(g->n_members > 0 && g->members[0]->ref[0] == 21 && g->members[0]->ref[1] == 5);
        CHECK(members_have(g, 21, 6) && members_have(g, 21, 9) && members_have(g, 21, 10));
        CHECK(!members_have(g, 21, 7) && !members_have(g, 21, 8));
    }
    app_test_shared_end();
}

/* Ken's air specials are moves of their own (sp_jshouryuu beside sp_shouryuu): each has its own entry and none is split. */
static void test_ken_keeps_his_air_versions_as_entries_of_their_own(void)
{
    OPEN(app, 0x27);
    app_populate_move_tree(app);
    const SgEntry *ground = entry_named(app, "Shouryuuken"), *air = entry_named(app, "Shouryuuken in the air");
    CHECK(ground != NULL && air != NULL && ground != air);
    if (ground) CHECK(!state_groups_entry_split(ground));
    if (air) CHECK(!state_groups_entry_split(air));
    const SgTree *t = app->sg_tree;
    size_t split = 0;
    for (size_t f = 0; t && f < t->folders.n; f++)
        for (size_t i = 0; i < t->folders.v[f]->entries.n; i++) split += state_groups_entry_split(t->folders.v[f]->entries.v[i]);
    CHECK_INT_EQ(split, 0);
    app_test_shared_end();
}

void suite_move_branches(void)
{
    test_darkness_illusion_splits_into_a_ground_and_an_air_strip();
    test_shadow_blade_has_an_air_branch();
    test_ken_keeps_his_air_versions_as_entries_of_their_own();
    app_test_shared_close();
}
