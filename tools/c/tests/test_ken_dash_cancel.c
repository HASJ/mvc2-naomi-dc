/* Ken's dash cancels out of specials and hypers: the prices and the limits of include/pl27_dash.h, which
   src/s_pl27.c applies in the game. */
#include "../../../include/pl27_dash.h"
#include "test.h"

void suite_ken_dash_cancel(void);

/* A special costs a third of a level on hit and a level guarded; a hyper costs a level either way. */
static void test_prices(void)
{
    CHECK_INT_EQ(PL27_GAUGE_LEVEL, 144);
    CHECK_INT_EQ(pl27_dash_cost(0, PL27_DASH_COMBO), 48);
    CHECK_INT_EQ(pl27_dash_cost(0, PL27_DASH_GUARD), 144);
    CHECK_INT_EQ(pl27_dash_cost(1, PL27_DASH_COMBO), 144);
    CHECK_INT_EQ(pl27_dash_cost(1, PL27_DASH_GUARD), 144);
    /* outside a combo and a guard string (a Hadouken cancelled before it touches): the price on hit */
    CHECK_INT_EQ(pl27_dash_cost(0, PL27_DASH_FREE), 48);
    CHECK_INT_EQ(pl27_dash_cost(1, PL27_DASH_FREE), 144);
    /* three specials that hit cost the level one guarded special does */
    CHECK_INT_EQ(3 * pl27_dash_cost(0, PL27_DASH_COMBO), pl27_dash_cost(0, PL27_DASH_GUARD));
}

/* A guarding opponent makes it a guard string even while a combo counts. */
static void test_kind(void)
{
    CHECK_INT_EQ(pl27_dash_kind(0, 0), PL27_DASH_FREE);
    CHECK_INT_EQ(pl27_dash_kind(0, 1), PL27_DASH_COMBO);
    CHECK_INT_EQ(pl27_dash_kind(1, 0), PL27_DASH_GUARD);
    CHECK_INT_EQ(pl27_dash_kind(1, 1), PL27_DASH_GUARD);
}

/* Three dash cancels a combo: the fourth is refused until the count is cleared. */
static void test_combo_limit(void)
{
    unsigned char combo = 0, guard = 0;
    int i;

    for (i = 0; i < 3; i++) {
        CHECK(pl27_dash_ok(PL27_DASH_COMBO, combo, guard));
        pl27_dash_add(PL27_DASH_COMBO, &combo, &guard);
    }
    CHECK_INT_EQ(combo, 3);
    CHECK_INT_EQ(guard, 0);
    CHECK(!pl27_dash_ok(PL27_DASH_COMBO, combo, guard));
    combo = 0; /* the combo ended */
    CHECK(pl27_dash_ok(PL27_DASH_COMBO, combo, guard));
}

/* One dash cancel a guard string: the second is refused until the count is cleared. */
static void test_guard_limit(void)
{
    unsigned char combo = 0, guard = 0;

    CHECK(pl27_dash_ok(PL27_DASH_GUARD, combo, guard));
    pl27_dash_add(PL27_DASH_GUARD, &combo, &guard);
    CHECK_INT_EQ(guard, 1);
    CHECK_INT_EQ(combo, 0);
    CHECK(!pl27_dash_ok(PL27_DASH_GUARD, combo, guard));
    guard = 0; /* the guard string ended */
    CHECK(pl27_dash_ok(PL27_DASH_GUARD, combo, guard));
}

/* The two counts don't spend each other, and a cancel outside both is never counted or refused. */
static void test_counts_apart(void)
{
    unsigned char combo = 0, guard = 0;
    int i;

    pl27_dash_add(PL27_DASH_GUARD, &combo, &guard);
    CHECK(!pl27_dash_ok(PL27_DASH_GUARD, combo, guard));
    CHECK(pl27_dash_ok(PL27_DASH_COMBO, combo, guard));
    for (i = 0; i < 3; i++) pl27_dash_add(PL27_DASH_COMBO, &combo, &guard);
    CHECK(!pl27_dash_ok(PL27_DASH_COMBO, combo, guard));
    CHECK_INT_EQ(guard, 1);
    guard = 0;
    CHECK(pl27_dash_ok(PL27_DASH_GUARD, combo, guard));
    CHECK(!pl27_dash_ok(PL27_DASH_COMBO, combo, guard));

    for (i = 0; i < 10; i++) {
        CHECK(pl27_dash_ok(PL27_DASH_FREE, combo, guard));
        pl27_dash_add(PL27_DASH_FREE, &combo, &guard);
    }
    CHECK_INT_EQ(combo, 3);
    CHECK_INT_EQ(guard, 0);
}

void suite_ken_dash_cancel(void)
{
    test_prices();
    test_kind();
    test_combo_limit();
    test_guard_limit();
    test_counts_apart();
}
