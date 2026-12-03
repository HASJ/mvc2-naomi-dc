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

/* The move entry whose key starts with `prefix` (a catalog move's "key@form"), NULL for none. */
static const SgEntry *entry_keyed(const App *app, const char *prefix)
{
    const SgTree *t = app->sg_tree;
    for (size_t f = 0; t && f < t->folders.n; f++)
        for (size_t i = 0; i < t->folders.v[f]->entries.n; i++) {
            const SgEntry *e = t->folders.v[f]->entries.v[i];
            if (!strcmp(e->kind, "move") && util_startswith(e->key, prefix)) return e;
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
        char *sel = selected_iid(app);
        CHECK(sel && !strcmp(sel, pick)); /* the picked branch row stays highlighted */
        free(sel);
        /* a sync of the highlight goes to the state under the cursor, in the Air branch */
        app_sync_tree_highlight(app);
        const int64_t air_first[2] = {22, 14};
        const char *afirst = move_tree_view_find_state(app->move_tree, e, SG_BRANCH_AIR, air_first);
        sel = selected_iid(app);
        CHECK(afirst != NULL && sel && !strcmp(sel, afirst));
        free(sel);
        free(pick);
    }
    app_test_shared_end();
}

/* The branch rows list their states: Ground 22:05 first, Air 22:14 first, each branch's members in its play order; a state of
 * both (the finish 22:19) has a row under each. A pick of an Air state row opens the Air strip with the cursor on that state's
 * first frame and keeps that row highlighted; a pick of a Ground state row, the Ground strip; the strip cursor into another
 * state moves the highlight to that state's row; go to a state of one branch lands on its row under that branch. */
static void test_the_branch_rows_list_their_states(void)
{
    OPEN(app, 0x03);
    app_populate_move_tree(app);
    const SgEntry *e = entry_named(app, "Darkness Illusion");
    CHECK(e != NULL);
    MoveTreeView *mt = app->move_tree;
    const SgItem *g = e ? state_groups_entry_branch(e, SG_BRANCH_GROUND) : NULL;
    const SgItem *a = e ? state_groups_entry_branch(e, SG_BRANCH_AIR) : NULL;
    const char *gid = mt && g ? move_tree_view_find_branch(mt, e, SG_BRANCH_GROUND) : NULL;
    const char *aid = mt && a ? move_tree_view_find_branch(mt, e, SG_BRANCH_AIR) : NULL;
    CHECK(gid != NULL && aid != NULL);
    if (!gid || !aid) {
        app_test_shared_end();
        return;
    }
    char *gcopy = util_xstrdup(gid), *acopy = util_xstrdup(aid);
    const SgItem *branches[2] = {g, a};
    const char *bids[2] = {gcopy, acopy};
    for (int b = 0; b < 2; b++) {
        TKC(tk, move_tree_view_view(mt), "children", bids[b]);
        StrList kids = tkc_result_list(tk);
        size_t states = 0;
        for (size_t i = 0; i < kids.n; i++) {
            const SgItem *it = NULL;
            CHECK(move_tree_view_row(mt, kids.v[i], NULL, &it) && it != NULL);
            if (!it || !state_groups_item_in_strip(e, it)) continue;
            CHECK(states < branches[b]->n_members && it == branches[b]->members[states]); /* the branch's play order */
            states++;
        }
        CHECK_INT_EQ(states, branches[b]->n_members);
        /* the states come first under the branch row: Ground 22:05, Air 22:14 */
        const SgItem *first = NULL;
        CHECK(kids.n > 0 && move_tree_view_row(mt, kids.v[0], NULL, &first) && first == branches[b]->members[0]);
        if (first) CHECK(first->ref[0] == 22 && first->ref[1] == (b ? 14 : 5));
        strlist_free(&kids);
    }
    /* no state row is directly under the entry row, and the finish is under both branches */
    const char *eid = move_tree_view_find(mt, e->key, NULL, NULL, NULL);
    CHECK(eid != NULL);
    if (eid) {
        TKC(tk, move_tree_view_view(mt), "children", eid);
        StrList kids = tkc_result_list(tk);
        for (size_t i = 0; i < kids.n; i++) {
            const SgItem *it = NULL;
            CHECK(move_tree_view_row(mt, kids.v[i], NULL, &it));
            CHECK(!it || !state_groups_item_in_strip(e, it));
        }
        strlist_free(&kids);
    }
    const int64_t finish[2] = {22, 19};
    const char *fg = move_tree_view_find_state(mt, e, SG_BRANCH_GROUND, finish);
    const char *fa = move_tree_view_find_state(mt, e, SG_BRANCH_AIR, finish);
    CHECK(fg != NULL && fa != NULL && (!fg || !fa || strcmp(fg, fa) != 0));
    if (fg) {
        TKC(tk, move_tree_view_view(mt), "parent", fg);
        CHECK_STR_EQ(tkc_result(tk), gcopy);
    }
    if (fa) {
        TKC(tk, move_tree_view_view(mt), "parent", fa);
        CHECK_STR_EQ(tkc_result(tk), acopy);
    }

    /* a pick of an Air state row (22:21, air only): the Air strip opens at that state's first frame, the row stays */
    const int64_t air_state[2] = {22, 21};
    const char *as = move_tree_view_find_state(mt, e, SG_BRANCH_AIR, air_state);
    CHECK(as != NULL);
    if (as) {
        char *pick = util_xstrdup(as);
        move_tree_view_pick(mt, pick);
        tkc_update(tk);
        CHECK_INT_EQ(app->strip_branch, SG_BRANCH_AIR);
        CHECK(app->current_action && app->current_action->group == 22 && app->current_action->anim_idx == 21);
        CHECK(strip_has(app, 22, 14) && !strip_has(app, 22, 5));
        CHECK(app->current_frame_idx > 0);
        CHECK_INT_EQ(app->current_frame_idx, app_current_state_first_frame(app));
        CHECK_INT_EQ(app->current_frame_idx, app_action_first_frame(app));
        char *sel = selected_iid(app);
        CHECK(sel && !strcmp(sel, pick));
        free(sel);
        /* the strip cursor into the strip's first state: the highlight goes to that state's row, under the Air branch */
        app_first_frame(app);
        const int64_t air_first[2] = {22, 14};
        const char *af = move_tree_view_find_state(app->move_tree, e, SG_BRANCH_AIR, air_first);
        sel = selected_iid(app);
        CHECK(af != NULL && sel && !strcmp(sel, af));
        free(sel);
        free(pick);
    }
    /* the finish 22:19 under the Ground branch opens the Ground strip, though the Air strip was open */
    fg = move_tree_view_find_state(app->move_tree, e, SG_BRANCH_GROUND, finish);
    if (fg) {
        char *pick = util_xstrdup(fg);
        move_tree_view_pick(app->move_tree, pick);
        tkc_update(tk);
        CHECK_INT_EQ(app->strip_branch, SG_BRANCH_GROUND);
        CHECK(app->current_action && app->current_action->group == 22 && app->current_action->anim_idx == 19);
        CHECK(strip_has(app, 22, 5));
        char *sel = selected_iid(app);
        CHECK(sel && !strcmp(sel, pick));
        free(sel);
        free(pick);
    }
    /* go to a state of the Air branch only lands on its row under that branch, the Air strip opening at it */
    CHECK(move_tree_view_goto(app->move_tree, e, a->members[0]));
    tkc_update(tk);
    const char *af = move_tree_view_find_state(app->move_tree, e, SG_BRANCH_AIR, a->members[0]->ref);
    char *sel = selected_iid(app);
    CHECK(af != NULL && sel && !strcmp(sel, af));
    free(sel);
    CHECK_INT_EQ(app->strip_branch, SG_BRANCH_AIR);
    CHECK(app->current_action && app->current_action->anim_idx == 14);
    free(gcopy);
    free(acopy);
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

/* Iron Man's Smart Bomb dispatches through `{ bomb_ground, bomb_air }` from pl_stance: the Ground strip is the ground
 * start-up 21:10 (bomb_init), the Air strip the air start-up 21:11 (bomb_air_init), neither holds the other's state. */
static void test_smart_bomb_splits_by_its_ground_and_air_table(void)
{
    OPEN(app, 0x33);
    app_populate_move_tree(app);
    const SgEntry *e = entry_keyed(app, "sp_bomb@");
    CHECK(e != NULL);
    const SgItem *g = e ? state_groups_entry_branch(e, SG_BRANCH_GROUND) : NULL;
    const SgItem *a = e ? state_groups_entry_branch(e, SG_BRANCH_AIR) : NULL;
    CHECK(g != NULL && a != NULL);
    if (g && a) {
        CHECK(members_have(g, 21, 10) && !members_have(g, 21, 11));
        CHECK(members_have(a, 21, 11) && !members_have(a, 21, 10));
        CHECK(app_open_tree_branch(app, e, SG_BRANCH_AIR, false));
        CHECK(strip_has(app, 21, 11) && !strip_has(app, 21, 10));
        CHECK(app_open_tree_branch(app, e, SG_BRANCH_GROUND, false));
        CHECK(strip_has(app, 21, 10) && !strip_has(app, 21, 11));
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
    /* a move that is not split lists its strip states under its entry row, in the strip's order */
    if (ground && app->move_tree) {
        const char *eid = move_tree_view_find(app->move_tree, ground->key, NULL, NULL, NULL);
        SgItemPtrs strip = state_groups_strip_items(ground, 0);
        CHECK(eid != NULL && strip.n > 0);
        if (eid) {
            TKC(tk, move_tree_view_view(app->move_tree), "children", eid);
            StrList kids = tkc_result_list(tk);
            size_t at = 0;
            for (size_t i = 0; i < kids.n; i++) {
                const SgItem *it = NULL;
                if (!move_tree_view_row(app->move_tree, kids.v[i], NULL, &it) || !it || !state_groups_item_in_strip(ground, it)) continue;
                CHECK(at < strip.n && it == strip.v[at]);
                at++;
            }
            CHECK_INT_EQ(at, strip.n);
            strlist_free(&kids);
        }
        VEC_FREE(&strip);
    }
    app_test_shared_end();
}

void suite_move_branches(void)
{
    test_darkness_illusion_splits_into_a_ground_and_an_air_strip();
    test_the_branch_rows_list_their_states();
    test_shadow_blade_has_an_air_branch();
    test_smart_bomb_splits_by_its_ground_and_air_table();
    test_ken_keeps_his_air_versions_as_entries_of_their_own();
    app_test_shared_close();
}
