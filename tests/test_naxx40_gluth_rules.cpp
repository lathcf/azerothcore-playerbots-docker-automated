// Standalone: g++ -std=c++17 -Wall -Wextra -Werror -o /tmp/nx40gl tests/test_naxx40_gluth_rules.cpp && /tmp/nx40gl
// Run from the overlay repo root AFTER the 0022 patch is applied to the fork (the header lives there).
#include "../azerothcore-wotlk/modules/mod-playerbots/src/Ai/Raid/Naxx/Naxx40GluthRules.h"
#include "../azerothcore-wotlk/modules/mod-playerbots/src/Ai/Raid/Naxx/Naxx40GluthStations.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

using namespace Naxx40GluthRules;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static bool Near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

constexpr float KITE_HEALER_TOL_FOR_TEST = 2.5f;  // NaxxActions_Gluth40.cpp KITE_HEALER_TOL

static Loop const kLoop{{3270.f, -3165.f}, 12.f, 8, 3.14159265f};

static void TestGeometry()
{
    Vec2 const p0 = LoopPoint(kLoop, 0);
    CHECK(Near(p0.x, 3258.f) && Near(p0.y, -3165.f));
    CHECK(NextLoopPoint(kLoop, 7) == 0);
    CHECK(NearestLoopPoint(kLoop, LoopPoint(kLoop, 5)) == 5);
    Vec2 const p1 = LoopPoint(kLoop, 1);
    float const a1 = std::atan2(p1.y - kLoop.c.y, p1.x - kLoop.c.x);
    CHECK(Near(a1, 3.14159265f - 3.14159265f / 4.f, 0.001f) || Near(a1, -(3.14159265f + 3.14159265f / 4.f) + 2.f * 3.14159265f, 0.001f));
    Vec2 const k = KiteTarget(kLoop, LoopPoint(kLoop, 2));
    Vec2 const p3 = LoopPoint(kLoop, 3);
    CHECK(Near(k.x, p3.x) && Near(k.y, p3.y));
    CHECK(HomePoint(kLoop, {3240.f, -3165.f}, 0) == 0);
    CHECK(HomePoint(kLoop, {3240.f, -3165.f}, 1) == 4);
}

static void TestSlow()
{
    Vec2 s[4];
    for (uint32_t k = 0; k < 4; ++k)
    {
        s[k] = SlowStation(kLoop, k);
        // Even k (Earthbind) at kiteR / 2; odd k (Frost Trap) ON the loop, where the chasing zombies pass.
        CHECK(Near(Dist(s[k], kLoop.c), k % 2 == 0 ? 6.f : 12.f));
    }
    // The odd stations sit on the loop circle at s_k = startAngle + k*pi/2 (loop points 6 and 2 for N = 8).
    CHECK(Near(s[1].x, LoopPoint(kLoop, 6).x) && Near(s[1].y, LoopPoint(kLoop, 6).y));
    CHECK(Near(s[3].x, LoopPoint(kLoop, 2).x) && Near(s[3].y, LoopPoint(kLoop, 2).y));
    for (uint32_t k = 0; k < 4; ++k)
    {
        Vec2 a{s[k].x - kLoop.c.x, s[k].y - kLoop.c.y};
        Vec2 b{s[(k + 1) % 4].x - kLoop.c.x, s[(k + 1) % 4].y - kLoop.c.y};
        CHECK(Near(a.x * b.x + a.y * b.y, 0.f, 0.01f));
    }
    for (uint32_t i = 0; i < kLoop.n; ++i)
    {
        bool ok = false;
        for (uint32_t k = 0; k < 4; ++k)
            if (Dist(LoopPoint(kLoop, i), s[k]) <= 10.f)
                ok = true;
        CHECK(ok);
    }
}

static void TestRest()
{
    CHECK(AssignZombie({0, 0}, {{5, 0}, {3, 0}}) == 1);
    CHECK(AssignZombie({0, 0}, {}) == -1);

    CHECK(GrabMethod(8, 10, Holder::Free, true, true, true) == Grab::Aoe);
    CHECK(GrabMethod(8, 10, Holder::Free, false, true, true) == Grab::Taunt);
    CHECK(GrabMethod(25, 10, Holder::Free, false, false, true) == Grab::Ranged);
    CHECK(GrabMethod(35, 20, Holder::Free, true, true, true) == Grab::Approach);
    CHECK(GrabMethod(35, 30, Holder::Free, true, true, true) == Grab::Leave);

    CHECK(SWAP_STACKS == 3);  // pull-11 fix: was 4
    CHECK(ShouldSwap(4, true, 9.9f, false, 100.0f));
    CHECK(ShouldSwap(3, true, 9.9f, false, 100.0f));
    CHECK(!ShouldSwap(2, true, 5, false, 100.0f));
    CHECK(!ShouldSwap(6, false, 5, false, 100.0f));
    CHECK(!ShouldSwap(6, true, 10.1f, false, 100.0f));

    CHECK(TranqOwner(0, {true, true}) == 0);
    CHECK(TranqOwner(1, {true, true}) == 1);
    CHECK(TranqOwner(1, {true, false}) == 0);
    CHECK(TranqOwner(2, {false, false}) == -1);
    CHECK(TranqOwner(5, {}) == -1);

    CHECK(CleanupActive(true, 1000, 0));
    CHECK(!CleanupActive(true, 2500, 0));
    CHECK(CleanupActive(true, 2500, 3));
    CHECK(!CleanupActive(true, 30000, 3));
    CHECK(!CleanupActive(false, 0, 9));

    // Pull-1 fix 3: decimated zombies (<= 10 %) by distance to Gluth, the slot wraps over them.
    std::vector<std::pair<Vec2, float>> z{{{9, 0}, 5.f}, {{0, 3}, 5.f}, {{1, 0}, 50.f}};
    CHECK(CleanupAssign(0, z, {0, 0}) == 1);
    CHECK(CleanupAssign(1, z, {0, 0}) == 0);
    CHECK(CleanupAssign(2, z, {0, 0}) == 1);
    std::vector<std::pair<Vec2, float>> tie{{{3, 0}, 5.f}, {{0, 3}, 5.f}};
    CHECK(CleanupAssign(0, tie, {0, 0}) == 0 && CleanupAssign(1, tie, {0, 0}) == 1);
    std::vector<std::pair<Vec2, float>> none{{{1, 0}, 11.f}, {{2, 0}, 50.f}};
    CHECK(CleanupAssign(0, none, {0, 0}) == -1);
    CHECK(CleanupAssign(3, {}, {0, 0}) == -1);

    // Pull-1 fix 2: the off tank after Decimate.
    // (castingOnMt = 3 = MT_PRECAST_MAX: the pull-8 pre-cast is not allowed, so these test the old rules.)
    CHECK(MtHealPick(90, true, 40, false, 3) == 1);
    CHECK(MtHealPick(40, true, 30, false, 3) == 1);
    CHECK(MtHealPick(40, true, 45, false, 3) == 0);
    CHECK(MtHealPick(90, true, 90, false, 3) == -1);
    CHECK(MtHealPick(90, true, 90, true, 3) == 0);
    CHECK(MtHealPick(90, false, 10, false, 3) == -1);
    CHECK(MtHealPick(70, true, 60, false, 3) == 0);
    CHECK(OT_HEAL_BELOW_PCT == 50.0f);

    // Pull-1 fix 1: kite heals only below half health.
    CHECK(KITE_HEAL_BELOW_PCT == 50.0f);

    // Pull-1 fix 4: eats = boss heal jumps of >= 4.5 % (5 % per zombie).
    CHECK(EatsFromHealthRise(72.0f, 72.0f) == 0);
    CHECK(EatsFromHealthRise(72.0f, 76.4f) == 0);
    CHECK(EatsFromHealthRise(72.0f, 76.5f) == 1);
    CHECK(EatsFromHealthRise(72.0f, 82.0f) == 2);
    CHECK(EatsFromHealthRise(72.0f, 88.0f) == 3);
    CHECK(EatsFromHealthRise(80.0f, 60.0f) == 0);

    CHECK(OpenerHold(8.1f, 0));
    CHECK(!OpenerHold(7.9f, 0));
    CHECK(!OpenerHold(30, 20000));

    // Taunt-capable first, then max health descending, ties lower guid.
    std::vector<TankKey> t{{true, 100, 5}, {true, 120, 9}, {true, 100, 2}};
    std::vector<size_t> const o = OrderTanks(t);
    CHECK(o.size() == 3 && o[0] == 1 && o[1] == 2 && o[2] == 0);
    std::vector<TankKey> pal{{false, 150, 1}, {true, 100, 5}, {false, 140, 3}, {true, 110, 7}};
    std::vector<size_t> const op = OrderTanks(pal);
    CHECK(op.size() == 4 && op[0] == 3 && op[1] == 1 && op[2] == 0 && op[3] == 2);

    CHECK(ThreatVetoed(0, 0, CapFor(CapRole::Dps)));
    CHECK(!ThreatVetoed(6000, 10000, CapFor(CapRole::Dps)));
    CHECK(ThreatVetoed(6600, 10000, CapFor(CapRole::Dps)));
    CHECK(ThreatStopped(9000, 10000, CapFor(CapRole::Dps)));
    CHECK(CapFor(CapRole::OffTank).limit == 1.00f && CapFor(CapRole::OffTank).stop == 1.05f);
}

// Pull-2 fixes: the grab order and the catcher (spec §3.5, §3.8).
static void TestPull2()
{
    // Grab method by holder.
    CHECK(GrabMethod(5, 5, Holder::Player, true, true, true) == Grab::Taunt);
    CHECK(GrabMethod(5, 5, Holder::Player, true, false, true) == Grab::Aoe);  // pull-12 fix: AoE after Taunt
    CHECK(GrabMethod(20, 5, Holder::Player, true, false, true) == Grab::Leave);
    CHECK(GrabMethod(35, 5, Holder::Player, true, true, true) == Grab::Leave);
    CHECK(GrabMethod(5, 40, Holder::Catcher, true, true, true) == Grab::Taunt);  // pull-12 fix: Taunt first
    CHECK(GrabMethod(20, 40, Holder::Catcher, true, false, false) == Grab::Leave);
    CHECK(GrabMethod(20, 20, Holder::Free, true, false, false) == Grab::Approach);
    CHECK(GrabMethod(20, 30, Holder::Free, true, false, false) == Grab::Leave);

    // Grab order: Free (nearest Gluth) > Catcher > Player (nearest the kiter).
    std::vector<GrabCandidate> c{{Holder::Player, 5.0f, 1.0f}, {Holder::Catcher, 30.0f, 2.0f},
                                 {Holder::Free, 40.0f, 25.0f}};
    std::vector<size_t> o = OrderGrabs(c);
    CHECK(o.size() == 3 && o[0] == 2 && o[1] == 1 && o[2] == 0);
    CHECK(GrabBefore(c[2], c[1]) && GrabBefore(c[1], c[0]) && !GrabBefore(c[0], c[2]));
    std::vector<GrabCandidate> f{{Holder::Free, 30.0f, 1.0f}, {Holder::Free, 12.0f, 28.0f}};
    o = OrderGrabs(f);
    CHECK(o.size() == 2 && o[0] == 1 && o[1] == 0);
    std::vector<GrabCandidate> h{{Holder::Catcher, 1.0f, 9.0f}, {Holder::Catcher, 50.0f, 4.0f}};
    o = OrderGrabs(h);
    CHECK(o[0] == 1);
    CHECK(GrabRank(Holder::Free) < GrabRank(Holder::Catcher) && GrabRank(Holder::Catcher) < GrabRank(Holder::Player));

    // Catch spot from the authored stations (pull-4 fix: on the SE spawn's C -> T line, C = ZOMBIE_SPAWNS[2]).
    Vec2 const t{3318.09f, -3121.96f};
    Vec2 const se = ZOMBIE_SPAWNS[CATCH_CORNER];
    CHECK(CATCH_CORNER == 2 && Near(se.x, 3308.3f) && Near(se.y, -3185.8f));
    Vec2 const cs = CatchSpot(t, se);
    CHECK(Near(cs.x, 3312.63f) && Near(cs.y, -3157.54f));
    CHECK(Near(Dist(cs, t), 36.0f));
    // On the C -> T line: no cross product, between T and C.
    float const cross = (cs.x - t.x) * (se.y - t.y) - (cs.y - t.y) * (se.x - t.x);
    CHECK(std::fabs(cross) / Dist(se, t) <= 0.01f);
    CHECK(Near(Dist(cs, t) + Dist(cs, se), Dist(t, se)));

    // Fix round 1: his eat check is GetDistance < 10, which subtracts both combat reaches (12 + 1.5).
    CHECK(Near(EAT_CENTER_RADIUS, 10.0f + GLUTH_COMBAT_REACH + ZOMBIE_COMBAT_REACH));
    CHECK(CATCH_MIN_FROM_BOSS >= EAT_CENTER_RADIUS + 4.5f);
    CHECK(CATCH_KEEP_FROM_BOSS > CATCH_MIN_FROM_BOSS);
    CHECK(Dist(cs, t) - LOOP_ARRIVE > CATCH_MIN_FROM_BOSS);

    // Catch method.
    CHECK(CatchMethod(8, true, true, true) == Catch::Aoe);
    CHECK(CatchMethod(8, false, true, true) == Catch::Taunt);
    CHECK(CatchMethod(20, false, false, true) == Catch::Ranged);
    CHECK(CatchMethod(20, false, false, false) == Catch::Intercept);
    CHECK(CatchMethod(25, false, false, false) == Catch::Intercept);
    CHECK(CatchMethod(31, true, true, true) == Catch::None);

    // Intercept point.
    Vec2 out{0, 0};
    CHECK(InterceptPoint({0, 60}, {0, 0}, {0, 36}, out));
    CHECK(Near(out.x, 0.0f) && Near(out.y, 32.0f));
    CHECK(!InterceptPoint({0, 25}, {0, 0}, {0, 36}, out));
    // A far side case: clamped to the leash, then accepted only outside CATCH_MIN_FROM_BOSS.
    bool const side = InterceptPoint({60, 0}, {0, 0}, {0, 36}, out);
    CHECK(Dist(out, {0, 36}) <= 15.01f);
    CHECK(!side || Dist(out, {0, 0}) >= 28.0f);
    bool const side2 = InterceptPoint({40, 50}, {0, 0}, {0, 36}, out);
    CHECK(Dist(out, {0, 36}) <= 15.01f);
    CHECK(side2 && Dist(out, {0, 0}) >= 28.0f);
}

// Pull-4 fixes: the catcher's home slides out toward C while he is near the spot; the slow-team refill picks.
static void TestPull4()
{
    Vec2 const t{3318.09f, -3121.96f};
    Vec2 const c = ZOMBIE_SPAWNS[CATCH_CORNER];
    Vec2 const cs = CatchSpot(t, c);
    Vec2 home{0, 0};
    // He on T: the catch spot itself.
    CHECK(CatchHome(t, c, t, home) && Near(home.x, cs.x) && Near(home.y, cs.y));
    // He 12 y off T toward the spot (24 y from it): slid out to the first point >= 28 y from him, 4 y further.
    Vec2 const near{t.x + 12.0f * (c.x - t.x) / Dist(t, c), t.y + 12.0f * (c.y - t.y) / Dist(t, c)};
    CHECK(CatchHome(t, c, near, home));
    CHECK(Dist(home, near) >= CATCH_MIN_FROM_BOSS);
    CHECK(Near(Dist(home, t), 40.0f));
    // He at the spot: as far out as needed, never past C.
    CHECK(CatchHome(t, c, cs, home) && Dist(home, cs) >= CATCH_MIN_FROM_BOSS && Dist(home, t) <= Dist(t, c) + 0.01f);
    // He on C (28.6 y from the spot): the spot itself.
    CHECK(CatchHome(t, c, c, home) && Near(home.x, cs.x) && Near(home.y, cs.y));
    // He midway between the spot and C: every point out to C is within CATCH_MIN_FROM_BOSS of him.
    CHECK(!CatchHome(t, c, Vec2{(cs.x + c.x) / 2.0f, (cs.y + c.y) / 2.0f}, home));
    // He anywhere along the K side of T, 9-12 y out (pull 4): a home exists.
    Vec2 const k{3278.09f, -3151.96f};
    for (float d = 9.0f; d <= 12.0f; d += 1.0f)
    {
        Vec2 const b{t.x + d * (k.x - t.x) / Dist(t, k), t.y + d * (k.y - t.y) / Dist(t, k)};
        CHECK(CatchHome(t, c, b, home) && Dist(home, b) >= CATCH_MIN_FROM_BOSS);
    }

    // Frost Trap refill: non-tranq first (lowest guid), else the lowest rotation index while taking it leaves
    // TRANQ_KEEP (3 since pull 8; pull-5 fix: was 1) tranq hunters.
    std::vector<SlowHunterCandidate> h{{true, 1, 5}, {false, 0, 9}, {true, 0, 7}, {false, 0, 8}};
    CHECK(PickSlowHunter(h, 2) == 3);
    std::vector<SlowHunterCandidate> tq{{true, 2, 5}, {true, 1, 9}};
    CHECK(PickSlowHunter(tq, 4) == 1);
    CHECK(PickSlowHunter(tq, 3) == -1);
    CHECK(PickSlowHunter(tq, 2) == -1);
    CHECK(PickSlowHunter(tq, 1) == -1);
    CHECK(PickSlowHunter({}, 3) == -1);
    // Earthbind refill: non-healers first, the tremor shaman last, then guid.
    std::vector<SlowShamanCandidate> s{{true, false, 1}, {false, true, 2}, {false, false, 9}, {false, false, 4}};
    CHECK(PickSlowShaman(s) == 3);
    std::vector<SlowShamanCandidate> s2{{false, true, 1}, {true, false, 9}};
    CHECK(PickSlowShaman(s2) == 1);
    std::vector<SlowShamanCandidate> s3{{false, true, 1}};
    CHECK(PickSlowShaman(s3) == 0);
    CHECK(PickSlowShaman({}) == -1);
    CHECK(RECENT_DEATH_MS == 10000);
}

// Pull-5 fixes: the Enrage swap hold, the MT threat floor, the tranq refill.
static void TestPull5()
{
    // Swap hold: the swap stacks (3 since pull 11) under Enrage wait; 6 stacks or the MT below 30 % forces it; no Enrage swaps as before.
    CHECK(SWAP_FORCE_STACKS == 6 && Near(SWAP_FORCE_HP_PCT, 30.0f));
    CHECK(!ShouldSwap(4, true, 5, true, 96.0f));
    CHECK(!ShouldSwap(3, true, 5, true, 96.0f));
    CHECK(ShouldSwap(3, true, 5, true, 29.9f));  // the force rule is unchanged at 3 stacks
    CHECK(!ShouldSwap(5, true, 5, true, 30.0f));
    CHECK(ShouldSwap(5, true, 5, true, 29.9f));
    CHECK(ShouldSwap(6, true, 5, true, 100.0f));
    CHECK(ShouldSwap(4, true, 5, false, 96.0f));
    CHECK(!ShouldSwap(2, true, 5, true, 10.0f));  // below SWAP_STACKS nothing swaps, forced or not
    CHECK(!ShouldSwap(6, true, 10.1f, true, 10.0f));  // the OT must still be in range
    CHECK(SwapHeldByEnrage(4, true, 50.0f) && !SwapHeldByEnrage(4, false, 50.0f));

    // MT threat floor: 1.6 x the top other threat, added when the deficit is >= 1000.
    CHECK(Near(MT_THREAT_FLOOR, 1.6f) && Near(MT_BOOST_MIN_DEFICIT, 1000.0f));
    CHECK(Near(MtThreatBoost(10000.0f, 10000.0f), 6000.0f));
    CHECK(Near(MtThreatBoost(15000.0f, 10000.0f), 1000.0f));
    CHECK(MtThreatBoost(15001.0f, 10000.0f) == 0.0f);  // deficit 999
    CHECK(MtThreatBoost(20000.0f, 10000.0f) == 0.0f);
    CHECK(MtThreatBoost(0.0f, 0.0f) == 0.0f);
    CHECK(Near(MtThreatBoost(0.0f, 1000.0f), 1600.0f));
    // After a boost the top DPS sits at 1 / 1.6 of the MT, 0.625 < the 0.80 veto: ~28 % room before the next boost.
    float const mt = 10000.0f + MtThreatBoost(10000.0f, 10000.0f);
    CHECK(Near(mt, 16000.0f) && !ThreatVetoed(10000.0f, mt, CapFor(CapRole::Dps)));

    // Tranq refill: a hunter in no Gluth role first (lowest guid), else a slow-team hunter (lowest guid).
    std::vector<TranqHunterCandidate> t{{true, 1}, {false, 9}, {false, 4}, {true, 2}};
    CHECK(PickTranqHunter(t) == 2);
    std::vector<TranqHunterCandidate> t2{{true, 7}, {true, 3}};
    CHECK(PickTranqHunter(t2) == 1);
    CHECK(PickTranqHunter({}) == -1);
    CHECK(TRANQ_KEEP == 3);
}

// Pull-3 diag: each zombie's corner is the nearest IP spawn point.
static void TestPull3()
{
    for (uint32_t i = 0; i < 3; ++i)
        CHECK(SpawnCorner(ZOMBIE_SPAWNS[i]) == i);
    CHECK(SpawnCorner({3300.f, -3180.f}) == 2);
    CHECK(SpawnCorner({3255.f, -3140.f}) == 1);
    CHECK(SpawnCorner({3270.f, -3165.f}) == 0);
}

// Pull-6 fixes: stack slots (the zombie-rescue killer pick was removed in pull 11).
static void TestPull6()
{
    Vec2 const st{3328.6f, -3111.26f};
    // One bot stands on the point itself; n bots on a 2.5 y circle, k-th at angle 2*pi*k/n, distinct.
    Vec2 const one = StackSlot(st, 0, 1);
    CHECK(Near(one.x, st.x) && Near(one.y, st.y));
    Vec2 const zero = StackSlot(st, 0, 0);
    CHECK(Near(zero.x, st.x) && Near(zero.y, st.y));
    for (uint32_t n = 2; n <= 14; ++n)
        for (uint32_t k = 0; k < n; ++k)
        {
            Vec2 const p = StackSlot(st, k, n);
            CHECK(Near(Dist(p, st), STACK_SLOT_RADIUS, 0.001f));
            for (uint32_t j = 0; j < k; ++j)
                CHECK(Dist(p, StackSlot(st, j, n)) > 0.5f);
        }
    Vec2 const s0 = StackSlot(st, 0, 4);
    CHECK(Near(s0.x, st.x + STACK_SLOT_RADIUS) && Near(s0.y, st.y));
    Vec2 const s1 = StackSlot(st, 1, 4);
    CHECK(Near(s1.x, st.x, 0.001f) && Near(s1.y, st.y + STACK_SLOT_RADIUS));
    CHECK(STACK_SLOT_TOL > STACK_SLOT_RADIUS);  // a bot on the point itself is on every slot
}

// Pull-7 fixes: TremorSpot (midpoint of the healer stack and T) and the healer-stack step-in leash.
static void TestPull7()
{
    Vec2 const hs{3328.60f, -3111.26f};
    Vec2 const t{3318.09f, -3121.96f};
    Vec2 const m = TremorSpot(hs, t);
    CHECK(Near(m.x, 3323.345f) && Near(m.y, -3116.61f));
    CHECK(Near(Dist(m, hs), Dist(m, t), 0.001f));
    CHECK(Near(Dist(m, hs), 7.50f));
    CHECK(Dist(m, hs) <= HEALER_STACK_LEASH);  // a healer tremor shaman on the spot is inside the stack's leash
    CHECK(TREMOR_CAST_AT == 3.0f && TREMOR_RECAST == 8.0f && TREMOR_SPOT_TOL == 3.0f);

    CHECK(HEALER_STACK_LEASH == 8.0f);
    // Inside the leash: unchanged.
    Vec2 const in{hs.x + 3.0f, hs.y - 4.0f};
    Vec2 const a = StackLeashPoint(hs, in);
    CHECK(Near(a.x, in.x) && Near(a.y, in.y));
    // Outside: the disc's edge on the line toward it.
    Vec2 const out{hs.x - 30.0f, hs.y - 40.0f};
    Vec2 const b = StackLeashPoint(hs, out);
    CHECK(Near(Dist(b, hs), HEALER_STACK_LEASH, 0.001f));
    CHECK(Near(b.x, hs.x - 4.8f) && Near(b.y, hs.y - 6.4f));
    // T (15 y away) clamps to 8 y toward T.
    Vec2 const c = StackLeashPoint(hs, t);
    CHECK(Near(Dist(c, hs), 8.0f, 0.001f) && Near(Dist(c, t), 7.0f));
}

// Pull-8 fixes: the MT pre-cast stagger and its last-moment cancel, the tranq-first hunter latch.
static void TestPull8()
{
    // Pre-cast: the MT at full health is healed while fewer than MT_PRECAST_MAX other MT-healer heals are casting.
    CHECK(MT_PRECAST_MAX == 3);
    CHECK(MtPrecastAllowed(0) && MtPrecastAllowed(2) && !MtPrecastAllowed(3) && !MtPrecastAllowed(4));
    CHECK(MtHealPick(100, false, 100, false, 0) == 0);
    CHECK(MtHealPick(100, false, 100, false, 2) == 0);
    CHECK(MtHealPick(100, false, 100, false, 3) == -1);
    CHECK(MtHealPick(100, true, 100, false, 5) == -1);
    // Damaged (below 80 %) or Decimate casting: the cap does not apply (as before pull 8).
    CHECK(MtHealPick(79, false, 100, false, 4) == 0);
    CHECK(MtHealPick(100, false, 100, true, 4) == 0);
    // The off-tank rule still comes first, pre-cast or not.
    CHECK(MtHealPick(100, true, 40, false, 0) == 1);
    CHECK(MtHealPick(30, true, 40, false, 0) == 0);  // the OT is not lower than the MT

    // Last-moment cancel: <= 300 ms left and the target still >= 95 %.
    CHECK(PRECAST_CANCEL_MS == 300 && Near(PRECAST_CANCEL_PCT, 95.0f));
    CHECK(ShouldCancelPrecast(300, 95.0f) && ShouldCancelPrecast(0, 100.0f));
    CHECK(!ShouldCancelPrecast(301, 100.0f));
    CHECK(!ShouldCancelPrecast(100, 94.9f));

    // Hunter latch: the tranq rotation first (TRANQ_MIN = 3), then the Frost Trap stations, then plain ranged.
    CHECK(TRANQ_MIN == 3);
    // Pull 8's raid (4 hunters, 2 trap stations): 3 tranq, 1 trap, the second trap station stays empty.
    CHECK(LatchHunter(0, 2) == HunterLatch::Tranq && LatchHunter(1, 2) == HunterLatch::Tranq &&
          LatchHunter(2, 2) == HunterLatch::Tranq && LatchHunter(3, 2) == HunterLatch::Slow);
    // 2 hunters: both tranq, no trap.
    CHECK(LatchHunter(0, 2) == HunterLatch::Tranq && LatchHunter(1, 2) == HunterLatch::Tranq);
    // 6 hunters: 3 tranq, 2 trap, 1 ranged.
    CHECK(LatchHunter(4, 2) == HunterLatch::Slow && LatchHunter(5, 2) == HunterLatch::Ranged);
    // No trap stations: the 4th hunter is ranged.
    CHECK(LatchHunter(3, 0) == HunterLatch::Ranged);
    // The slow refill keeps 3 tranq: 3 tranq hunters left, none is taken; 4, the lowest rotation index is.
    std::vector<SlowHunterCandidate> tq{{true, 0, 5}, {true, 1, 6}, {true, 2, 7}};
    CHECK(PickSlowHunter(tq, 3) == -1);
    CHECK(PickSlowHunter(tq, 4) == 0);
}

// Pull-8 fix + exit-door fix: the stacks. Healer slots STACK_FROM_T +- 2 y from T (the MT's spot) and <= 38 y (heal
// range), ranged slots >= STACK_FROM_T - 2 and <= 40 y (30 + his 12 y combat reach - 2); TremorSpot is the midpoint,
// inside the tremor pulse's 28 y bound to T. The 36 y Roar-clear distance does not fit inside the room (the stations
// tool steps down to STACK_FROM_T, 32 y), so slots are >= 30 y, not ROAR_RADIUS + GLUTH_CHASE_STOP (34 y), from T.
static void TestRoarStacks()
{
    namespace S = Naxx40GluthStations;
    CHECK(Near(ROAR_RADIUS, 20.0f) && Near(GLUTH_CHASE_STOP, 14.0f) && Near(ROAR_CLEAR_FROM_T, 36.0f));
    CHECK(Near(STACK_FROM_T, 32.0f) && Near(STACK_FROM_T_MIN, 26.0f));
    CHECK(Near(STACK_SLOT_RADIUS, 2.0f) && STACK_SLOT_TOL > STACK_SLOT_RADIUS);
    CHECK(Near(Dist(S::HEALER_STACK, S::T), STACK_FROM_T, 0.5f));
    float const rs = Dist(S::RANGED_STACK, S::T);
    CHECK(rs >= STACK_FROM_T - 0.01f && rs <= 38.0f + 0.01f);
    float const apart = Dist(S::RANGED_STACK, S::HEALER_STACK);
    CHECK(apart >= 5.0f - 0.01f && apart <= 8.0f + 0.01f);
    for (uint32_t n = 2; n <= 12; ++n)
        for (uint32_t k = 0; k < n; ++k)
        {
            float const h = Dist(StackSlot(S::HEALER_STACK, k, n), S::T);
            float const r = Dist(StackSlot(S::RANGED_STACK, k, n), S::T);
            CHECK(h >= STACK_FROM_T - STACK_SLOT_RADIUS - 0.01f && h <= 38.0f + 0.01f);
            CHECK(r >= STACK_FROM_T - STACK_SLOT_RADIUS - 0.01f && r <= 40.0f + 0.01f);
        }
    Vec2 const m = TremorSpot(S::HEALER_STACK, S::T);
    CHECK(Near(Dist(m, S::T), STACK_FROM_T / 2.0f, 0.05f) && Dist(m, S::T) <= 28.0f);
    CHECK(Dist(m, S::HEALER_STACK) <= 28.0f);
}

// Pull-9 fixes (the rescue reach checks were removed in pull 11): the real spell range and the ranged pull-in, the second catch spot, field-held
// zombies.
static void TestPull9()
{
    namespace S = Naxx40GluthStations;
    // 2. Spell::CheckRange at cast start: centre distance < max range + both reaches (strict).
    CHECK(InSpellRange(43.4f, 30.0f, 1.5f, 12.0f) && !InSpellRange(43.5f, 30.0f, 1.5f, 12.0f));
    CHECK(InSpellRange(48.4f, 35.0f, 1.5f, 12.0f) && !InSpellRange(48.5f, 35.0f, 1.5f, 12.0f));
    CHECK(InSpellRange(32.9f, 30.0f, 1.5f, 1.5f) && !InSpellRange(33.0f, 30.0f, 1.5f, 1.5f));
    // Pull-in: in range -> unchanged; out of range -> toward T by ceil(shortfall) + 1, never inside ROAR_CLEAR_MIN.
    CHECK(Near(ROAR_CLEAR_MIN, 26.0f));
    Vec2 const t{0.0f, 0.0f};
    Vec2 const slot{0.0f, 36.0f};
    Vec2 p = RangedPullIn(slot, t, 40.0f, 43.5f);
    CHECK(Near(p.x, slot.x) && Near(p.y, slot.y));
    p = RangedPullIn(slot, t, 46.2f, 43.5f);  // shortfall 2.7 -> 3 + 1 = 4 y
    CHECK(Near(p.x, 0.0f) && Near(p.y, 32.0f));
    CHECK(InSpellRange(46.2f - 4.0f, 30.0f, 1.5f, 12.0f));  // a target on the line: in range from the pulled slot
    p = RangedPullIn(slot, t, 60.0f, 43.5f);  // 17.5 short: clamped at ROAR_CLEAR_MIN from T
    CHECK(Near(Dist(p, t), ROAR_CLEAR_MIN));
    p = RangedPullIn(Vec2{0.0f, 25.0f}, t, 60.0f, 43.5f);  // already inside ROAR_CLEAR_MIN: never moved
    CHECK(Near(p.y, 25.0f));
    p = RangedPullIn(slot, t, 43.5f, 43.5f);  // exactly at the limit is out of range: pulled 1 y
    CHECK(Near(p.y, 35.0f));
    // The shipped ranged slots with Gluth on T (centre 33.3-37.3 y) need no pull-in for 30 y casters (43.5 y reach)
    // or 35 y hunters; with him at his 14 y chase stop on the far side of T, every slot does.
    for (uint32_t n = 2; n <= 12; ++n)
        for (uint32_t i = 0; i < n; ++i)
        {
            Vec2 const s = StackSlot(S::RANGED_STACK, i, n);
            CHECK(InSpellRange(Dist(s, S::T), 30.0f, 1.5f, GLUTH_COMBAT_REACH));
            float const ux = (S::T.x - S::RANGED_STACK.x) / Dist(S::T, S::RANGED_STACK);
            float const uy = (S::T.y - S::RANGED_STACK.y) / Dist(S::T, S::RANGED_STACK);
            Vec2 const far{S::T.x + ux * GLUTH_CHASE_STOP, S::T.y + uy * GLUTH_CHASE_STOP};
            float const reach = 30.0f + 1.5f + GLUTH_COMBAT_REACH;
            CHECK(!InSpellRange(Dist(s, far), 30.0f, 1.5f, GLUTH_COMBAT_REACH));
            Vec2 const q = RangedPullIn(s, S::T, Dist(s, far), reach);
            CHECK(InSpellRange(Dist(q, far), 30.0f, 1.5f, GLUTH_COMBAT_REACH));
            CHECK(Dist(q, S::T) >= ROAR_CLEAR_MIN - 0.01f);
        }

    // 3. The second catch spot (pull-13 fix: on the WEST spawn's C -> T line), >= 6 y from the spawn, >= 28 y from T.
    CHECK(CatcherCorner(0) == CATCH_CORNER && CatcherCorner(1) == CATCH2_CORNER && CATCH2_CORNER == 1 &&
          CATCH_CORNER == 2);
    Vec2 const w = ZOMBIE_SPAWNS[CatcherCorner(1)];
    Vec2 const c2 = S::CATCH_SPOT_2;
    float const cross = (c2.x - S::T.x) * (w.y - S::T.y) - (c2.y - S::T.y) * (w.x - S::T.x);
    CHECK(std::fabs(cross) / Dist(w, S::T) <= 0.02f);
    CHECK(Dist(c2, S::T) >= 28.0f && Dist(c2, w) >= 6.0f - 0.01f);
    CHECK(Near(Dist(c2, S::T) + Dist(c2, w), Dist(S::T, w), 0.02f));
    // Not on the SE line any more: catcher 0's spot and catcher 1's are on different corners.
    CHECK(Dist(c2, CatchSpot(S::T, ZOMBIE_SPAWNS[CATCH_CORNER])) > 30.0f);
    // Its home: the spot while he is clear of it, else slid out toward the WEST spawn (as the first catcher's).
    Vec2 home{0, 0};
    CHECK(CatchHome(S::T, w, S::T, home, Dist(S::T, c2)) && Dist(home, c2) <= 0.02f);
    Vec2 const near2{c2.x + 1.0f, c2.y};
    bool const ok2 = CatchHome(S::T, w, near2, home, Dist(S::T, c2));
    CHECK(!ok2 || (Dist(home, near2) >= CATCH_MIN_FROM_BOSS && Dist(home, w) < Dist(c2, w) + 0.01f));
    // Pull-13 fix: a boss 25 y short of the spot on that line slides home out toward the west spawn, never toward SE.
    Vec2 const toward{c2.x + (S::T.x - w.x) * 25.0f / Dist(S::T, w), c2.y + (S::T.y - w.y) * 25.0f / Dist(S::T, w)};
    CHECK(CatchHome(S::T, w, toward, home, Dist(S::T, c2)) && Dist(home, toward) >= CATCH_MIN_FROM_BOSS &&
          Dist(home, w) < Dist(c2, w) - 0.5f);

    // 4. Field-held zombies: ranked first (nearest the kiter), AoE -> Taunt -> approach (when allowed), never ranged.
    CHECK(GrabRank(Holder::Field) < GrabRank(Holder::Free) && GrabRank(Holder::Free) < GrabRank(Holder::Catcher) &&
          GrabRank(Holder::Catcher) < GrabRank(Holder::Player));
    std::vector<GrabCandidate> g{{Holder::Free, 1.0f, 2.0f}, {Holder::Field, 50.0f, 20.0f},
                                 {Holder::Field, 50.0f, 9.0f}, {Holder::Player, 1.0f, 1.0f}};
    std::vector<size_t> o = OrderGrabs(g);
    CHECK(o.size() == 4 && o[0] == 2 && o[1] == 1 && o[2] == 0 && o[3] == 3);
    CHECK(GrabMethod(8, 30, Holder::Field, true, true, true) == Grab::Taunt);  // pull-12 fix: Taunt first
    CHECK(GrabMethod(20, 30, Holder::Field, true, true, true) == Grab::Taunt);
    CHECK(GrabMethod(20, 30, Holder::Field, true, false, true) == Grab::Leave);       // no ranged grab
    CHECK(GrabMethod(20, 30, Holder::Field, true, false, true, true) == Grab::Approach);
    CHECK(GrabMethod(40, 5, Holder::Field, true, true, true) == Grab::Leave);         // taunt out of range
    CHECK(GrabMethod(40, 5, Holder::Field, true, true, true, true) == Grab::Approach);
    // The free / player rules are unchanged by the new argument.
    CHECK(GrabMethod(35, 20, Holder::Free, true, true, true, false) == Grab::Approach);
    CHECK(GrabMethod(5, 5, Holder::Player, false, false, true, true) == Grab::Leave);
    // Approach allowed: chased only with the victim within 15 y of its path point; else within 25 y of K.
    CHECK(Near(FIELD_APPROACH_STOP, 8.0f) && Near(FIELD_APPROACH_PATH, 15.0f));
    CHECK(FieldApproachAllowed(true, 15.0f, 99.0f) && !FieldApproachAllowed(true, 15.1f, 0.0f));
    CHECK(FieldApproachAllowed(false, 99.0f, 25.0f) && !FieldApproachAllowed(false, 0.0f, 25.1f));
    // The kite-healer spot and the slow stations are within the unchased bound.
    CHECK(Dist(S::KITE_HEALER_SPOT, S::LOOP.c) + KITE_HEALER_TOL_FOR_TEST <= GRAB_APPROACH_FROM_K);
    for (uint32_t s = 0; s < 4; ++s)
        CHECK(Dist(SlowStation(S::LOOP, s), S::LOOP.c) <= GRAB_APPROACH_FROM_K);
}

// Pull-11 fixes: kiters / catchers taunt stack-held zombies (the approach point and the assignment).
static void TestPull11()
{
    CHECK(Near(STACK_TAUNT_RANGE, 28.0f) && Near(STACK_TAUNT_MAX_TRIP, 35.0f) &&
          Near(STACK_TAUNT_MIN_FROM_BOSS, 28.0f));
    Vec2 const boss{0.0f, 0.0f};
    Vec2 p{0.0f, 0.0f};
    // Already within 28 y of the zombie: stay.
    CHECK(StackApproachPoint({60.0f, 20.0f}, {60.0f, 45.0f}, {60.0f, 46.0f}, boss, p) && Near(p.x, 60.0f) &&
          Near(p.y, 20.0f));
    // A clear line: walks toward the victim, stops 27 y (28 - aim margin) short of the zombie.
    CHECK(StackApproachPoint({60.0f, -40.0f}, {60.0f, 45.0f}, {60.0f, 46.0f}, boss, p));
    CHECK(Near(p.x, 60.0f) && Near(Dist(p, {60.0f, 46.0f}), STACK_TAUNT_RANGE - STACK_TAUNT_AIM_MARGIN, 0.02f));
    CHECK(Dist(p, boss) >= STACK_TAUNT_MIN_FROM_BOSS);
    // The line crosses his 28 y disc before reaching range: clamped just outside the disc, false (wait there).
    Vec2 const from{-80.0f, 0.0f};
    Vec2 const victim{80.0f, 1.0f};
    Vec2 const zombie{81.0f, 1.0f};
    bool const reaches = StackApproachPoint(from, victim, zombie, boss, p);
    CHECK(!reaches);
    CHECK(Dist(p, boss) >= STACK_TAUNT_MIN_FROM_BOSS - 0.01f && Dist(p, boss) <= STACK_TAUNT_MIN_FROM_BOSS + 0.2f);
    CHECK(p.x < 0.0f);  // on the near side, never through him
    // The disc is entered only after the range point: no clamp.
    CHECK(StackApproachPoint({-80.0f, 40.0f}, {80.0f, 40.0f}, {20.0f, 40.0f}, boss, p));
    CHECK(Near(Dist(p, {20.0f, 40.0f}), 27.0f, 0.02f) && Dist(p, boss) >= STACK_TAUNT_MIN_FROM_BOSS);
    // Starting inside his disc: the nearest legal point, radially out.
    StackApproachPoint({10.0f, 0.0f}, {10.0f, 90.0f}, {10.0f, 91.0f}, boss, p);
    CHECK(Near(p.x, STACK_TAUNT_MIN_FROM_BOSS) && Near(p.y, 0.0f));
    // A victim nearer than the aim radius on the line: the walk ends on the victim.
    CHECK(StackApproachPoint({100.0f, 100.0f}, {100.0f, 140.0f}, {100.0f, 160.0f}, boss, p));
    CHECK(Near(p.y, 133.0f, 0.02f));

    // Trip: only a chased kiter is bounded, by its current loop point.
    StackField const kChased{{0, 0}, true, true, true, {0.0f, 0.0f}};
    CHECK(StackTripOk(kChased, {35.0f, 0.0f}) && !StackTripOk(kChased, {35.1f, 0.0f}));
    StackField const kFree{{0, 0}, true, true, false, {0.0f, 0.0f}};
    StackField const catcher{{0, 0}, true, false, true, {0.0f, 0.0f}};
    CHECK(StackTripOk(kFree, {90.0f, 0.0f}) && StackTripOk(catcher, {90.0f, 0.0f}));

    // Assignment. Fields: 0 kiter, 1 kiter, 2 catcher, 3 catcher. Gluth far away (no clamp).
    Vec2 const far{-500.0f, -500.0f};
    std::vector<StackField> f = {
        {{100.0f, 0.0f}, true, true, false, {100.0f, 0.0f}},
        {{140.0f, 0.0f}, true, true, false, {140.0f, 0.0f}},
        {{200.0f, 0.0f}, true, false, false, {0.0f, 0.0f}},
        {{0.0f, 0.0f}, false, false, false, {0.0f, 0.0f}},  // dead / opener
    };
    // The nearer kiter.
    std::vector<StackHeld> z = {{{110.0f, 50.0f}, {110.0f, 51.0f}, -1}};
    std::vector<StackPick> a = AssignStackTaunts(z, f, far);
    CHECK(a.size() == 1 && a[0].field == 0 && !a[0].wait);
    // A catcher nearer than both kiters.
    z = {{{205.0f, 30.0f}, {205.0f, 31.0f}, -1}};
    a = AssignStackTaunts(z, f, far);
    CHECK(a[0].field == 2 && !a[0].wait);
    // One zombie per field bot: two zombies nearest kiter 0, the second goes to the next nearest.
    z = {{{100.0f, 40.0f}, {100.0f, 41.0f}, -1}, {{101.0f, 40.0f}, {101.0f, 41.0f}, -1}};
    a = AssignStackTaunts(z, f, far);
    CHECK(a[0].field == 0 && a[1].field == 1);
    // Sticky: last refresh's bot keeps it while alive and eligible, even when another is nearer now.
    z = {{{100.0f, 40.0f}, {100.0f, 41.0f}, 2}};
    a = AssignStackTaunts(z, f, far);
    CHECK(a[0].field == 2);
    // Sticky to a dead bot: re-picked.
    z = {{{100.0f, 40.0f}, {100.0f, 41.0f}, 3}};
    a = AssignStackTaunts(z, f, far);
    CHECK(a[0].field == 0);
    // A chased kiter past the trip: the other kiter / catcher is tried.
    std::vector<StackField> f2 = f;
    f2[0].chased = true;  // kiter 0's loop point is (100, 0); the zombie is 90 y out
    z = {{{100.0f, 90.0f}, {100.0f, 91.0f}, -1}};
    a = AssignStackTaunts(z, f2, far);
    CHECK(a[0].field == 1 && !a[0].wait);
    // Every field bot ineligible (both kiters chased, no catcher): the nearest waits.
    std::vector<StackField> f3 = {f2[0], f2[1]};
    f3[1].chased = true;
    a = AssignStackTaunts(z, f3, far);
    CHECK(a[0].field == 0 && a[0].wait);
    // No living field bot: none.
    std::vector<StackField> f4 = {f[3]};
    a = AssignStackTaunts(z, f4, far);
    CHECK(a[0].field == -1);
    CHECK(AssignStackTaunts({}, f, far).empty());
}

// Pull-12 fixes: held zombies Taunt before AoE; the threat handoff from a catcher (amount, eat guard, kiter pick).
static void TestPull12()
{
    // Grab order for held zombies: Taunt (<= 30 y) -> AoE (<= 10 y) -> the rest. Free keeps AoE first.
    for (Holder h : {Holder::Field, Holder::Player, Holder::Catcher})
    {
        CHECK(GrabMethod(8, 30, h, true, true, true) == Grab::Taunt);
        CHECK(GrabMethod(8, 30, h, true, false, true) == Grab::Aoe);
        CHECK(GrabMethod(12, 30, h, true, false, false) == Grab::Leave);
    }
    CHECK(GrabMethod(8, 10, Holder::Free, true, true, true) == Grab::Aoe);
    CHECK(GrabMethod(20, 30, Holder::Catcher, true, false, true) == Grab::Ranged);
    CHECK(GrabMethod(20, 30, Holder::Player, true, false, true) == Grab::Leave);  // no ranged grab off a player
    CHECK(GrabMethod(20, 30, Holder::Field, true, false, true) == Grab::Leave);
    CHECK(GrabMethod(20, 30, Holder::Field, true, false, true, true) == Grab::Approach);

    // Threat amount: own -> 1.5 x top + 1000.
    CHECK(Near(HANDOFF_THREAT_MULT, 1.5f) && Near(HANDOFF_THREAT_ADD, 1000.0f) && HANDOFF_RETRY_MS == 3000);
    CHECK(Near(HANDOFF_GLUTH_CLEAR, 28.0f));
    CHECK(Near(HandoffThreatAdd(0.0f, 2000.0f), 4000.0f));
    CHECK(Near(HandoffThreatAdd(500.0f, 2000.0f), 3500.0f));
    CHECK(Near(HandoffThreatAdd(0.0f, 0.0f), 1000.0f));
    CHECK(Near(HandoffThreatAdd(5000.0f, 2000.0f), 0.0f));  // already above: nothing

    // Segment-to-point distance.
    CHECK(Near(SegmentPointDist({0, 0}, {10, 0}, {5, 3}), 3.0f));
    CHECK(Near(SegmentPointDist({0, 0}, {10, 0}, {-4, 3}), 5.0f));  // beyond the start: the endpoint
    CHECK(Near(SegmentPointDist({0, 0}, {10, 0}, {13, 4}), 5.0f));  // beyond the end
    CHECK(Near(SegmentPointDist({2, 2}, {2, 2}, {5, 6}), 5.0f));    // degenerate segment

    // Kiter pick: Gluth at the origin, the zombie at (0, 60).
    Vec2 const boss{0.0f, 0.0f};
    Vec2 const zombie{0.0f, 60.0f};
    bool held = true;
    // Both clear: the nearer.
    std::vector<HandoffKiter> k = {{{40.0f, 60.0f}, true}, {{-20.0f, 60.0f}, true}};
    CHECK(PickHandoffKiter(zombie, k, boss, held) == 1 && !held);
    // The nearer one's path passes near him (kiter across him at (0, -40)): the other one.
    k = {{{30.0f, 70.0f}, true}, {{0.0f, -40.0f}, true}};
    CHECK(PickHandoffKiter(zombie, k, boss, held) == 0 && !held);
    k = {{{0.0f, -40.0f}, true}, {{30.0f, 70.0f}, true}};
    CHECK(PickHandoffKiter(zombie, k, boss, held) == 1 && !held);
    // Exactly at the clear radius passes; just inside is blocked.
    CHECK(PickHandoffKiter({-50.0f, 28.0f}, {{{50.0f, 28.0f}, true}}, boss, held) == 0 && !held);
    CHECK(PickHandoffKiter({-50.0f, 27.9f}, {{{50.0f, 27.9f}, true}}, boss, held) == -1 && held);
    // Every path near him: held.
    k = {{{0.0f, -40.0f}, true}, {{5.0f, -50.0f}, true}};
    CHECK(PickHandoffKiter(zombie, k, boss, held) == -1 && held);
    // A dead kiter is skipped, even when nearer.
    k = {{{1.0f, 60.0f}, false}, {{40.0f, 60.0f}, true}};
    CHECK(PickHandoffKiter(zombie, k, boss, held) == 1);
    // No living kiter: -1, not held.
    k = {{{1.0f, 60.0f}, false}, {{40.0f, 60.0f}, false}};
    CHECK(PickHandoffKiter(zombie, k, boss, held) == -1 && !held);
}

int main()
{
    TestGeometry();
    TestSlow();
    TestRest();
    TestPull2();
    TestPull3();
    TestPull4();
    TestPull5();
    TestPull6();
    TestPull7();
    TestPull8();
    TestRoarStacks();
    TestPull9();
    TestPull11();
    TestPull12();
    if (g_fail == 0)
        std::printf("all ok\n");
    return g_fail;
}
