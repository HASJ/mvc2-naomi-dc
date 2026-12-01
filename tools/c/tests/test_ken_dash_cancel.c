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

/* The rise's first half, in whole gravity steps: the LP launches at 20, the HP at 32. */
static void test_rise_half(void)
{
    int s0 = PL27_JSHOURYUU_STEPS(0);
    int s1 = PL27_JSHOURYUU_STEPS(1);
    int s;

    CHECK_INT_EQ(s0, 20);
    CHECK_INT_EQ(s1, 32);
    CHECK_INT_EQ(pl27_rise_left(20), 210);
    for (s = 20; s >= 14; s--) CHECK(pl27_rise_half_ck(s, s0));
    for (s = 13; s >= 1; s--) CHECK(!pl27_rise_half_ck(s, s0));
    for (s = 32; s >= 23; s--) CHECK(pl27_rise_half_ck(s, s1));
    for (s = 22; s >= 1; s--) CHECK(!pl27_rise_half_ck(s, s1));
}

/* args: touched, air, hp, routine_2, hit_end, steps, steps0 */
static int ok(int touched, int air, int hp, int r2, int hit_end, int steps, int steps0)
{
    return pl27_shouryuu_dash_ok(touched, air, hp, r2, hit_end, steps, steps0);
}

/* 623LP: until he leaves the ground (routine_2 1 is the ground, 2 up, 3 down, 4 landed). */
static void test_shouryuu_lp_ground(void)
{
    CHECK(ok(1, 0, 0, 0, 0, 0, 0));
    CHECK(ok(1, 0, 0, 1, 0, 0, 0));
    CHECK(!ok(1, 0, 0, 2, 0, 0, 0));
    CHECK(!ok(1, 0, 0, 3, 0, 0, 0));
    CHECK(!ok(1, 0, 0, 4, 0, 0, 0));
    /* the air steps mean nothing on the ground */
    CHECK(!ok(1, 0, 0, 2, 0, 20, 20));
    /* a whiff: refused with everything else allowed */
    CHECK(!ok(0, 0, 0, 1, 0, 0, 0));
}

/* j623LP: on the ground of the start, and the first half of the rise. */
static void test_shouryuu_lp_air(void)
{
    int s0 = PL27_JSHOURYUU_STEPS(0);

    CHECK(ok(1, 1, 0, 1, 0, s0, s0));
    CHECK(ok(1, 1, 0, 2, 0, 20, s0));
    CHECK(ok(1, 1, 0, 2, 0, 14, s0));
    CHECK(!ok(1, 1, 0, 2, 0, 13, s0));
    CHECK(!ok(1, 1, 0, 2, 0, 1, s0));
    CHECK(!ok(1, 1, 0, 3, 0, 20, s0));
    CHECK(!ok(1, 1, 0, 4, 0, 20, s0));
    /* a whiff */
    CHECK(!ok(0, 1, 0, 1, 0, s0, s0));
    CHECK(!ok(0, 1, 0, 2, 0, 20, s0));
}

/* 623HP: once the first hit has touched, up to the frame before the second hit (hit_end), wherever he is. */
static void test_shouryuu_hp_ground(void)
{
    CHECK(ok(1, 0, 1, 1, 0, 0, 0));
    CHECK(ok(1, 0, 1, 2, 0, 0, 0));
    CHECK(ok(1, 0, 1, 3, 0, 0, 0));
    CHECK(!ok(1, 0, 1, 1, 1, 0, 0));
    CHECK(!ok(1, 0, 1, 2, 1, 0, 0));
    CHECK(!ok(1, 0, 1, 3, 1, 0, 0));
    /* a first hit that missed leaves no window: the second hit set up closes it, no touch never opens it */
    CHECK(!ok(0, 0, 1, 1, 0, 0, 0));
    CHECK(!ok(0, 0, 1, 2, 0, 0, 0));
    CHECK(!ok(0, 0, 1, 1, 1, 0, 0));
}

/* j623HP: the init (0x50) has no active frame, so its first hit is the first mark (56) and its second the next (57):
   the window runs from the 56's touch to the frame before 57 is set up (hit_end). The LP's half-rise limit does not apply. */
static void test_shouryuu_hp_air(void)
{
    int s1 = PL27_JSHOURYUU_STEPS(1);

    CHECK(ok(1, 1, 1, 2, 0, s1, s1));
    CHECK(ok(1, 1, 1, 2, 0, 22, s1));
    CHECK(ok(1, 1, 1, 2, 0, 3, s1));
    CHECK(ok(1, 1, 1, 3, 0, 0, s1));
    CHECK(!ok(1, 1, 1, 2, 1, s1, s1));
    CHECK(!ok(1, 1, 1, 3, 1, 0, s1));
    CHECK(!ok(0, 1, 1, 2, 0, s1, s1));
    CHECK(!ok(0, 1, 1, 1, 0, s1, s1));
}

void suite_ken_dash_cancel(void)
{
    test_rise_half();
    test_shouryuu_lp_ground();
    test_shouryuu_lp_air();
    test_shouryuu_hp_ground();
    test_shouryuu_hp_air();
    test_prices();
    test_kind();
    test_combo_limit();
    test_guard_limit();
    test_counts_apart();
}
