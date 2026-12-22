// Standalone: g++ -std=c++17 -Wall -Wextra -Werror -o /tmp/nx40gb tests/test_naxx40_grobbulus_rules.cpp && /tmp/nx40gb
// Run from the overlay repo root AFTER the 0022 patch is applied to the fork (the header lives there).
#include "../azerothcore-wotlk/modules/mod-playerbots/src/Ai/Raid/Naxx/Naxx40GrobbulusRules.h"
#include "../azerothcore-wotlk/modules/mod-playerbots/src/Ai/Raid/Naxx/Naxx40GrobbulusStations.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace Naxx40GrobbulusRules;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static bool Near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

// Pin the constants to the spec.
static_assert(ARRIVE_RADIUS == 4.0f && CONE_GUARD_DEG == 20.0f && SPRAY_RANGE == 45.0f && CLOUD_NEAR_BOSS == 5.0f);
static_assert(STEP_FALLBACK_MS == 18000 && CLOUD_FRESH_MS == 3000 && CLOUD_DAMAGE_MS == 61000);
static_assert(INJ_CLEAR == 25.0f && INJ_CLOUD_MARGIN == 3.0f && INJ_TIME_MARGIN_S == 1.5f && RUNAWAY_DIST == 25.0f);
static_assert(THREAT_HEADROOM == 1500.0f && TRAIL_RADIUS == 10.0f && TRAIL_HALF_DEG == 60.0f);
static_assert(MT_HEAL_BELOW_PCT == 90.0f && SLIME_OVERFLOW_COUNT == 2 && SLIME_OVERFLOW_MS == 10000);

static Ring const kRing{{3281.23f, -3310.38f}, 35.f, 8, 3.14159265f};
// The fixture keeps the original 4.5 y melee seat (the stations header ships 6.5) so the transit test still proves the
// next point's melee seats are inside the cone guard; tankAhead is the real chase rest distance, 8.75 y.
static SeatOffsets const kOff{4.5f, 40.f, 20.f, 23.f, 35.f, 3.f, 9.f, 6.f, 8.75f};

static float Facing(Vec2 from, Vec2 to) { return std::atan2(to.y - from.y, to.x - from.x); }

static float OffFacingDeg(Vec2 boss, float facing, Vec2 p)
{
    float d = std::atan2(p.y - boss.y, p.x - boss.x) - facing;
    d = std::atan2(std::sin(d), std::cos(d));
    return std::fabs(d) / DEG;
}

template <typename F>
static void ForEachSeat(uint32_t i, F&& fn)
{
    Seat const seats[] = {Seat::Melee, Seat::Ranged, Seat::Healer};
    for (Seat s : seats)
        for (uint32_t count = 1; count <= 12; ++count)
            for (uint32_t slot = 0; slot < count; ++slot)
                fn(SeatSpot(kRing, i, s, slot, count, kOff));
}

static void TestRing()
{
    Vec2 const p0 = RingPoint(kRing, 0);
    CHECK(Near(p0.x, 3246.23f) && Near(p0.y, -3310.38f));
    CHECK(Next(kRing, 7) == 0);
    CHECK(Next(kRing, 0) == 1);
    CHECK(NearestRingPoint(kRing, RingPoint(kRing, 3)) == 3);
    for (uint32_t i = 0; i < 8; ++i)
        CHECK(NearestRingPoint(kRing, RingPoint(kRing, i)) == i);

    // Clockwise: point 1's angle is pi - pi/4.
    Vec2 const p1 = RingPoint(kRing, 1);
    float const a1 = 3.14159265f - 3.14159265f / 4.0f;
    CHECK(Near(p1.x, 3281.23f + 35.f * std::cos(a1)) && Near(p1.y, -3310.38f + 35.f * std::sin(a1)));
    CHECK(Near((p1.x - 3281.23f) / 35.f, -0.70710678f) && Near((p1.y - -3310.38f) / 35.f, 0.70710678f));
}

static void TestConeSafetyAtRest()
{
    for (uint32_t i = 0; i < 8; ++i)
    {
        Vec2 const boss = RingPoint(kRing, i);
        float const facing = Facing(boss, TankSpot(kRing, i, kOff));
        ForEachSeat(i, [&](Vec2 p) { CHECK(!InSprayCone(boss, facing, p)); });
        // R14: facing along the chord extension, every seat is >= 90 + 22.5 - 40 = 72.5 degrees off it.
        ForEachSeat(i, [&](Vec2 p) { CHECK(OffFacingDeg(boss, facing, p) >= 72.5f - 0.05f); });
        CHECK(!InSprayCone(boss, facing, SlimeSpot(kRing, i, kOff)));
        // The tank spot itself is dead ahead.
        CHECK(InSprayCone(boss, facing, TankSpot(kRing, i, kOff)));
    }
}

static void TestConeSafetyInTransit()
{
    for (uint32_t i = 0; i < 8; ++i)
    {
        uint32_t const n = Next(kRing, i);
        Vec2 const a = RingPoint(kRing, i);
        Vec2 const b = RingPoint(kRing, n);
        Vec2 const boss{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
        float const facing = Facing(boss, TankSpot(kRing, n, kOff));
        ForEachSeat(i, [&](Vec2 p) { CHECK(!InSprayCone(boss, facing, p)); });
        // Walking the chord, the seats of the point he is leaving stay >= 58.6 degrees off his facing.
        ForEachSeat(i, [&](Vec2 p) { CHECK(OffFacingDeg(boss, facing, p) >= 58.5f); });
        CHECK(!InSprayCone(boss, facing, SlimeSpot(kRing, i, kOff)));

        // At least one melee seat of the NEXT point is in the cone: seats switch on arrival, not on the step.
        bool any = false;
        for (uint32_t count = 1; count <= 12; ++count)
            for (uint32_t slot = 0; slot < count; ++slot)
                if (InSprayCone(boss, facing, SeatSpot(kRing, n, Seat::Melee, slot, count, kOff)))
                    any = true;
        CHECK(any);
    }
}

static void TestSeatFan()
{
    for (uint32_t i = 0; i < 8; ++i)
    {
        Seat const seats[] = {Seat::Melee, Seat::Ranged, Seat::Healer};
        for (Seat s : seats)
        {
            std::vector<Vec2> v;
            for (uint32_t slot = 0; slot < 12; ++slot)
                v.push_back(SeatSpot(kRing, i, s, slot, 12, kOff));
            // Melee have a deliberately tight 4.5 y seat; only ranged/healer fans are held to the gap.
            if (s == Seat::Melee)
                continue;
            for (size_t a = 0; a < v.size(); ++a)
                for (size_t b = a + 1; b < v.size(); ++b)
                    CHECK(Dist(v[a], v[b]) >= 2.9f);
        }
    }

    // Count 1 lies exactly on the inward radial at rangedIn.
    Vec2 const p = RingPoint(kRing, 0);
    Vec2 const s = SeatSpot(kRing, 0, Seat::Ranged, 0, 1, kOff);
    Vec2 const in = InwardRadial(kRing, 0);
    CHECK(Near(s.x, p.x + 20.f * in.x, 0.001f) && Near(s.y, p.y + 20.f * in.y, 0.001f));
    CHECK(Near(Dist(s, p), 20.f, 0.001f));

    // Slime spot and tank spot follow the Rulings.
    Vec2 const t = ClockwiseTangent(kRing, 2);
    Vec2 const rp = RingPoint(kRing, 2);
    Vec2 const in2 = InwardRadial(kRing, 2);
    // Ruling R14: the tank spot is on the chord P(i-1) -> P(i), extended 8.75 y past P(i) (point 0 wraps to 7).
    for (uint32_t i = 0; i < 8; ++i)
    {
        Vec2 const prev = RingPoint(kRing, (i + 7) % 8);
        Vec2 const cur = RingPoint(kRing, i);
        Vec2 const ts = TankSpot(kRing, i, kOff);
        CHECK(Near(Dist(ts, cur), 8.75f, 0.001f));
        CHECK(Near(Dist(ts, prev), Dist(cur, prev) + 8.75f, 0.002f));  // collinear, beyond P(i)
        // Pi/N (22.5 degrees) outward of the clockwise tangent: never toward the ring's inside.
        Vec2 const ti = ClockwiseTangent(kRing, i);
        Vec2 const ni = InwardRadial(kRing, i);
        float const ux = (ts.x - cur.x) / 8.75f, uy = (ts.y - cur.y) / 8.75f;
        CHECK(Near(ux * ti.x + uy * ti.y, std::cos(22.5f * DEG), 0.001f));
        CHECK(ux * ni.x + uy * ni.y < 0.f);
    }
    Vec2 const ss = SlimeSpot(kRing, 2, kOff);
    CHECK(Near(ss.x, rp.x + 9.f * in2.x - 6.f * t.x, 0.001f) && Near(ss.y, rp.y + 9.f * in2.y - 6.f * t.y, 0.001f));
    // Clockwise tangent at point 0 (angle pi) is (0, 1): up the y axis.
    Vec2 const t0 = ClockwiseTangent(kRing, 0);
    CHECK(Near(t0.x, 0.f, 0.001f) && Near(t0.y, 1.f, 0.001f));
}

static void TestTrail()
{
    Vec2 const boss{100.f, 200.f};
    for (int deg = 0; deg < 360; deg += 30)
    {
        float const facing = static_cast<float>(deg) * DEG;
        for (uint32_t count = 1; count <= 12; ++count)
            for (uint32_t slot = 0; slot < count; ++slot)
            {
                Vec2 const p = TrailSpot(boss, facing, slot, count);
                CHECK(Near(Dist(boss, p), 10.f, 0.001f));
                CHECK(OffFacingDeg(boss, facing, p) >= 120.f - 0.01f);
            }
    }
}

static void TestSimpleRules()
{
    Vec2 const b{0.f, 0.f};
    CHECK(Arrived(b, {3.9f, 0.f}));
    CHECK(!Arrived(b, {4.1f, 0.f}));

    CHECK(!ShouldStep(false, false, 17999));
    CHECK(ShouldStep(false, false, 18000));
    CHECK(ShouldStep(true, false, 0));
    CHECK(ShouldStep(false, true, 0));

    CHECK(Near(CloudReach(0), 2.f, 0.0001f));
    CHECK(Near(CloudReach(60000), 17.f, 0.001f));
    CHECK(CloudReach(61000) > 0.f);
    CHECK(CloudReach(61001) == 0.f);

    // Cone: in range and on axis, out of range, off axis.
    CHECK(InSprayCone(b, 0.f, {30.f, 0.f}));
    CHECK(!InSprayCone(b, 0.f, {46.f, 0.f}));
    CHECK(!InSprayCone(b, 0.f, {30.f, 30.f}));
    CHECK(InSprayCone(b, 0.f, {30.f, 10.f}, 41.f));
    // Wrap-around at +-pi.
    CHECK(InSprayCone(b, 3.1f, {-30.f, -1.f}));
}

static void TestInjection()
{
    std::vector<Vec2> const others{{0.f, 0.f}};
    std::vector<Cloud> const none;
    std::vector<int> const noneTaken;

    // Picks the farther of two feasible spots.
    {
        std::vector<InjCandidate> c{{{30.f, 0.f}, 10.f}, {{40.f, 0.f}, 10.f}};
        CHECK(PickInjectionSpot(c, others, none, none, 10.f, 7.f, noneTaken) == 1);
    }
    // Skips a spot within reach+3 of a live cloud.
    {
        std::vector<InjCandidate> c{{{40.f, 0.f}, 10.f}, {{30.f, 0.f}, 10.f}};
        std::vector<Cloud> clouds{{{40.f, 5.f}, 4.f}};  // dist 5 < 4 + 3
        CHECK(PickInjectionSpot(c, others, clouds, none, 10.f, 7.f, noneTaken) == 1);
        std::vector<Cloud> gone{{{40.f, 5.f}, 0.f}};  // reach 0 = no cloud
        CHECK(PickInjectionSpot(c, others, gone, none, 10.f, 7.f, noneTaken) == 0);
    }
    // Skips one whose pathLen exceeds runSpeed * (t - 1.5).
    {
        std::vector<InjCandidate> c{{{40.f, 0.f}, 60.f}, {{30.f, 0.f}, 10.f}};
        CHECK(PickInjectionSpot(c, others, none, none, 10.f, 7.f, noneTaken) == 1);  // budget 7*8.5 = 59.5
    }
    // Skips a taken spot.
    {
        std::vector<InjCandidate> c{{{40.f, 0.f}, 10.f}, {{30.f, 0.f}, 10.f}};
        CHECK(PickInjectionSpot(c, others, none, none, 10.f, 7.f, std::vector<int>{0}) == 1);
    }
    // Unreachable (negative pathLen) is skipped.
    {
        std::vector<InjCandidate> c{{{40.f, 0.f}, -1.f}, {{30.f, 0.f}, 10.f}};
        CHECK(PickInjectionSpot(c, others, none, none, 10.f, 7.f, noneTaken) == 1);
    }
    // None clear 25 y: the largest-margin reachable spot wins.
    {
        std::vector<InjCandidate> c{{{10.f, 0.f}, 5.f}, {{20.f, 0.f}, 5.f}, {{15.f, 0.f}, 5.f}};
        CHECK(PickInjectionSpot(c, others, none, none, 10.f, 7.f, noneTaken) == 1);
    }
    // Margin accounts for clouds as well.
    {
        std::vector<InjCandidate> c{{{20.f, 0.f}, 5.f}, {{15.f, 0.f}, 5.f}};
        std::vector<Cloud> clouds{{{20.f, 2.f}, 10.f}};  // cand0 margin = 2-13 = -11; cand1 = min(-10, 5.4-13)
        CHECK(PickInjectionSpot(c, others, clouds, none, 10.f, 7.f, noneTaken) == 1);
    }
    // R24 (pull 2): live-cloud clearance outranks room. cand0 is far from the others but on a young cloud; cand1 is
    // crowded but clear. The old fallback took cand0 (min(-5, -6) = -6 beat min(-12, inf) = -12) and the carrier died
    // in the cloud waiting out its aura.
    {
        std::vector<InjCandidate> c{{{20.f, 0.f}, 5.f}, {{13.f, 0.f}, 5.f}};
        std::vector<Cloud> clouds{{{20.f, 0.f}, 3.f}};  // cand0 margin 0-3-3 = -6; cand1 7-6 = 1
        CHECK(PickInjectionSpot(c, others, clouds, none, 10.f, 7.f, noneTaken) == 1);
        // Live-clear but future-conflicting still beats in-cloud.
        std::vector<Cloud> future{{{13.f, 0.f}, 2.f}};
        CHECK(PickInjectionSpot(c, others, clouds, future, 10.f, 7.f, noneTaken) == 1);
    }
    // R24: CloudsGrownBy grows reach by 0.25 y/s, caps at the damage end, drops gone clouds.
    {
        std::vector<Cloud> const in{{{0.f, 0.f}, 5.f}, {{9.f, 9.f}, 0.f}, {{1.f, 1.f}, CloudReach(60000)}};
        std::vector<Cloud> const g = CloudsGrownBy(in, 10000);
        CHECK(g.size() == 2);
        CHECK(Near(g[0].reach, 7.5f, 0.01f));
        CHECK(Near(g[1].reach, CloudReach(CLOUD_DAMAGE_MS), 0.01f));
        CHECK(InjectionSpotSwallowed({7.f, 0.f}, g));
        CHECK(!InjectionSpotSwallowed({30.f, 0.f}, g));
        CHECK(!InjectionSpotSwallowed({9.f, 0.f}, {g[0]}));
        CHECK(!InjectionSpotSwallowed({7.f, 0.f}, {}));
    }
    // Nothing reachable in time.
    {
        std::vector<InjCandidate> c{{{40.f, 0.f}, 100.f}, {{30.f, 0.f}, -1.f}};
        CHECK(PickInjectionSpot(c, others, none, none, 10.f, 7.f, noneTaken) == -1);
        CHECK(PickInjectionSpot(c, others, none, none, 1.f, 7.f, std::vector<int>{}) == -1);  // t < margin
        CHECK(PickInjectionSpot({}, others, none, none, 10.f, 7.f, noneTaken) == -1);
    }
    // No other players: every reachable spot is clear, first wins.
    {
        std::vector<InjCandidate> c{{{40.f, 0.f}, 10.f}, {{30.f, 0.f}, 10.f}};
        CHECK(PickInjectionSpot(c, {}, none, none, 10.f, 7.f, noneTaken) == 0);
    }
}

static void TestRunAway()
{
    Vec2 const bot{3281.23f, -3300.f};
    Vec2 const cen{3281.23f, -3310.f};
    Vec2 const p = RunAwaySpot(bot, cen, kRing);
    CHECK(Dist(p, kRing.c) <= kRing.r + 0.001f);
    // Inside the ring a full 25 y step is taken: bot is 10 y north of C, +25 north is 35 = R exactly.
    CHECK(Near(Dist(p, bot), 25.f, 0.05f) || Dist(p, kRing.c) >= kRing.r - 0.01f);
    // Far outside gets clamped back onto the ring.
    Vec2 const q = RunAwaySpot({3281.23f + 30.f, -3310.38f}, {3281.23f + 20.f, -3310.38f}, kRing);
    CHECK(Near(Dist(q, kRing.c), 35.f, 0.01f));
    // Bot on the centroid: a fixed direction, still inside the ring.
    Vec2 const r = RunAwaySpot(cen, cen, kRing);
    CHECK(Near(Dist(r, cen), 25.f, 0.001f) && Dist(r, kRing.c) <= kRing.r + 0.001f);
}

static void TestThreatAndCounts()
{
    CHECK(ThreatVetoed(0.f, 0.f, CapFor(CapRole::Dps)));
    CHECK(!ThreatVetoed(6000.f, 10000.f, CapFor(CapRole::Dps)));
    CHECK(ThreatVetoed(6600.f, 10000.f, CapFor(CapRole::Dps)));
    CHECK(ThreatStopped(9000.f, 10000.f, CapFor(CapRole::Dps)));
    CHECK(!ThreatStopped(8900.f, 10000.f, CapFor(CapRole::Dps)));
    CHECK(ThreatStopped(5.f, 0.f, CapFor(CapRole::Dps)));
    CHECK(!ThreatStopped(0.f, 0.f, CapFor(CapRole::Dps)));
    Cap const st = CapFor(CapRole::SlimeTank);
    CHECK(st.limit == 1.00f && st.stop == 1.05f);
    Cap const d = CapFor(CapRole::Dps);
    CHECK(d.limit == 0.80f && d.stop == 0.90f);
    // None never vetoes, even against a zero reference.
    Cap const n = CapFor(CapRole::None);
    CHECK(!ThreatVetoed(1e9f, 1.f, n) && !ThreatVetoed(0.f, 0.f, n));
    CHECK(!ThreatStopped(1e9f, 1.f, n) && !ThreatStopped(1.f, 0.f, n));

    CHECK(MtHealerCount(12) == 6 && MtHealerCount(5) == 3 && MtHealerCount(1) == 1 && MtHealerCount(0) == 0);
    CHECK(AssignSlimeTank({2, 0, 1}) == 1);
    CHECK(AssignSlimeTank({1, 1, 1}) == 0);
    CHECK(AssignSlimeTank({}) == -1);

    CHECK(RangedJoinSlimes(2, 10001));
    CHECK(!RangedJoinSlimes(2, 9999));
    CHECK(!RangedJoinSlimes(1, 60000));
}

// Every anchor FutureOccupancy lists for ring point i (ring, tank, slime spot, seats of the max/1 counts).
static std::vector<Vec2> AnchorsOf(Ring const& ring, SeatOffsets const& o, uint32_t i)
{
    std::vector<Vec2> v{RingPoint(ring, i), TankSpot(ring, i, o), SlimeSpot(ring, i, o)};
    Seat const seats[] = {Seat::Melee, Seat::Ranged, Seat::Healer};
    uint32_t const maxes[] = {FUTURE_MELEE_MAX, FUTURE_RANGED_MAX, FUTURE_HEALER_MAX};
    for (int r = 0; r < 3; ++r)
        for (uint32_t count : {uint32_t(1), maxes[r]})
            for (uint32_t slot = 0; slot < count; ++slot)
                v.push_back(SeatSpot(ring, i, seats[r], slot, count, o));
    return v;
}

static bool IsAnchorOf(Vec2 p, std::vector<Vec2> const& anchors)
{
    for (Vec2 const& a : anchors)
        if (Dist(a, p) < 0.001f)
            return true;
    return false;
}

static float FutureMargin(Vec2 spot, std::vector<Cloud> const& future)
{
    float m = 1e9f;
    for (Cloud const& c : future)
        m = std::fmin(m, Dist(spot, c.p) - c.reach - INJ_CLOUD_MARGIN);
    return m;
}

// Ruling R19: the injected cloud must clear where the raid will stand.
static void TestFutureOccupancy()
{
    static_assert(STEP_PERIOD_MS == 15000 && ARRIVAL_SLACK_MS == 6000);
    // (a) seat point 0, explosion in 10 s.
    std::vector<Cloud> const f = FutureOccupancy(kRing, kOff, 0, 10000);
    uint32_t const perPoint = 3 + (1 + FUTURE_MELEE_MAX) + (1 + FUTURE_RANGED_MAX) + (1 + FUTURE_HEALER_MAX);
    CHECK(perPoint == 44);
    CHECK(f.size() == 5 * perPoint);  // points 1..5; 6 and 7 open after the cloud stops hurting
    uint32_t perPointHits[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (Cloud const& c : f)
    {
        CHECK(c.reach > 0.0f && c.reach <= CloudReach(CLOUD_DAMAGE_MS) + 0.0001f);
        for (uint32_t i = 0; i < 8; ++i)
            if (IsAnchorOf(c.p, AnchorsOf(kRing, kOff, i)))
                ++perPointHits[i];
    }
    CHECK(perPointHits[0] == 0);
    for (uint32_t i = 1; i <= 4; ++i)
        CHECK(perPointHits[i] > 0);
    // j >= 6: the window opens at 15000 (j - 1) - 10000 >= 65000 > 61000.
    CHECK(perPointHits[6] == 0 && perPointHits[7] == 0);
    // Reach grows with j: point 1 sees the cloud at <= 11 s, point 5 at its full 61 s.
    for (Cloud const& c : f)
    {
        if (IsAnchorOf(c.p, {RingPoint(kRing, 1)}))
            CHECK(Near(c.reach, CloudReach(11000), 0.001f));
        if (IsAnchorOf(c.p, {RingPoint(kRing, 5)}))
            CHECK(Near(c.reach, CloudReach(CLOUD_DAMAGE_MS), 0.001f));
    }
    // No fuse (the aura ended now): j = 1 opens at 0 and j = 1..5 overlap the cloud (j = 5 opens at 60 s).
    CHECK(FutureOccupancy(kRing, kOff, 3, 0).size() == 5 * perPoint);
    // An empty ring yields nothing.
    CHECK(FutureOccupancy(Ring{{0.f, 0.f}, 35.f, 0, 0.f}, kOff, 0, 0).empty());

    // (b) Just outside the ring at the CURRENT point beats just outside it at point 2 (index 0, listed first).
    float const a0 = RingAngle(kRing, 0);
    float const a2 = RingAngle(kRing, 2);
    float const out = kRing.r + 5.0f;
    Vec2 const atCur{kRing.c.x + out * std::cos(a0), kRing.c.y + out * std::sin(a0)};
    Vec2 const atP2{kRing.c.x + out * std::cos(a2), kRing.c.y + out * std::sin(a2)};
    std::vector<InjCandidate> const cands{{atP2, 10.f}, {atCur, 10.f}};
    std::vector<Cloud> const none;
    CHECK(PickInjectionSpot(cands, {}, none, none, 10.f, 7.f, {}) == 0);  // without the future list: first wins
    CHECK(PickInjectionSpot(cands, {}, none, f, 10.f, 7.f, {}) == 1);
    CHECK(FutureMargin(atCur, f) >= 0.0f && FutureMargin(atP2, f) < 0.0f);

    // R22 (b): future clearance is a hard filter in the fallback. Neither candidate clears INJ_CLEAR; the one with the
    // better live margin but a future conflict loses to the future-clear one.
    {
        std::vector<Vec2> const crowd{{atCur.x + 10.f, atCur.y}, {atP2.x + 20.f, atP2.y}};
        std::vector<InjCandidate> const two{{atP2, 10.f}, {atCur, 10.f}};
        CHECK(PickInjectionSpot(two, crowd, none, f, 10.f, 7.f, {}) == 1);
        // With nothing future-clear, the old all-margins rule still answers.
        std::vector<InjCandidate> const onlyBad{{atP2, 10.f}};
        CHECK(PickInjectionSpot(onlyBad, crowd, none, f, 10.f, 7.f, {}) == 0);
    }

    // R23 (j = 0): before the first arrival the target point's own seats count, one step later than seated j = 1.
    {
        std::vector<Cloud> const entry = FutureOccupancy(kRing, kOff, 0, 10000, true);
        uint32_t hits0 = 0;
        for (Cloud const& c : entry)
            if (IsAnchorOf(c.p, AnchorsOf(kRing, kOff, 0)))
            {
                ++hits0;
                CHECK(Near(c.reach, CloudReach(11000), 0.001f));  // window [0, 21000] - 10000
            }
        CHECK(hits0 == perPoint);
        CHECK(entry.size() == 5 * perPoint);  // points 0..4 (point 5 is now j' = 6: opens at 65 s)
    }

    // R23 (Tn): a later step means larger reaches at the same j.
    {
        CHECK(FutureExplodeInMs(10000, true, true, 3000) == 10000 - 12000);
        CHECK(FutureExplodeInMs(10000, true, false, 3000) == 10000);  // walking: the step already happened
        CHECK(FutureExplodeInMs(10000, false, true, 3000) == 10000);  // not seated
        CHECK(FutureExplodeInMs(10000, true, true, 20000) == 10000);  // the step is overdue
        std::vector<Cloud> const now = FutureOccupancy(kRing, kOff, 0, FutureExplodeInMs(10000, true, true, 15000));
        std::vector<Cloud> const later = FutureOccupancy(kRing, kOff, 0, FutureExplodeInMs(10000, true, true, 3000));
        float rNow = 0.f, rLater = 0.f;
        for (Cloud const& c : now)
            if (IsAnchorOf(c.p, {RingPoint(kRing, 2)}))
                rNow = c.reach;
        for (Cloud const& c : later)
            if (IsAnchorOf(c.p, {RingPoint(kRing, 2)}))
                rLater = c.reach;
        CHECK(rNow > 0.f && rLater > rNow);
        CHECK(Near(rLater - rNow, 0.00025f * 12000.f, 0.001f));
    }
}

// Ruling R22 (c): a full seated raid on the fixture, live clouds on the 4 previous points, a 10 s fuse: every seat
// point has a feasible pick, and it is never ahead of the kite (nearest ring point not seat + 1..seat + 3).
static void TestInjectionFeasibleSeated()
{
    std::vector<Vec2> const wake = WakeSpots(kRing);
    CHECK(wake.size() == 8);
    for (uint32_t k = 0; k < 8; ++k)
    {
        CHECK(Near(Dist(wake[k], kRing.c), kRing.r + WAKE_OUT, 0.001f));
        // Mid-gap: equidistant from points k and k + 1.
        CHECK(Near(Dist(wake[k], RingPoint(kRing, k)), Dist(wake[k], RingPoint(kRing, (k + 1) % 8)), 0.001f));
    }
    std::vector<InjCandidate> cands;
    for (Vec2 const& w : wake)
        cands.push_back({w, 10.f});
    for (uint32_t i = 0; i < 8; ++i)
    {
        float const a = RingAngle(kRing, i);
        cands.push_back({{kRing.c.x + (kRing.r + 5.f) * std::cos(a), kRing.c.y + (kRing.r + 5.f) * std::sin(a)}, 10.f});
    }
    Seat const seats[] = {Seat::Melee, Seat::Ranged, Seat::Healer};
    uint32_t const maxes[] = {FUTURE_MELEE_MAX, FUTURE_RANGED_MAX, FUTURE_HEALER_MAX};
    for (uint32_t s = 0; s < 8; ++s)
    {
        std::vector<Vec2> others{TankSpot(kRing, s, kOff), SlimeSpot(kRing, s, kOff)};
        for (int r = 0; r < 3; ++r)
            for (uint32_t slot = 0; slot < maxes[r]; ++slot)
                others.push_back(SeatSpot(kRing, s, seats[r], slot, maxes[r], kOff));
        std::vector<Cloud> live;
        for (uint32_t k = 1; k <= 4; ++k)
            live.push_back({RingPoint(kRing, (s + 8 - k) % 8), CloudReach(15000 * k)});
        std::vector<Cloud> const future = FutureOccupancy(kRing, kOff, s, 10000);
        int const pick = PickInjectionSpot(cands, others, live, future, 10.f, 7.f, {});
        CHECK(pick >= 0);
        if (pick < 0)
            continue;
        Vec2 const p = cands[size_t(pick)].p;
        uint32_t const ahead = (NearestRingPoint(kRing, p) + 8 - s) % 8;
        CHECK(ahead < 1 || ahead > 3);
        // Future-clear and clear of the live clouds: the wake spot 1.5 points behind the seat. The trailing healer seat
        // (slot 0 of 12) is 24.69 y from it, 0.3 y inside INJ_CLEAR, so it wins through fallback (i), still outside
        // the 20 y Mutagen Explosion.
        float minOthers = 1e9f;
        for (Vec2 const& o : others)
            minOthers = std::fmin(minOthers, Dist(p, o));
        CHECK(minOthers > 20.0f && FutureMargin(p, future) >= 0.0f);
        CHECK(Near(Dist(p, wake[(s + 6) % 8]), 0.f, 0.001f));
        for (Cloud const& c : live)
            CHECK(Dist(p, c.p) >= c.reach + INJ_CLOUD_MARGIN);
    }
}

// Ruling R20 / R23: a bot inside a cloud leaves it to a stable spot.
static void TestEscapeSpot()
{
    Ring const room{{0.f, 0.f}, 35.f, 8, PI_F};
    Vec2 const farBoss{500.f, 500.f};  // no cone in reach
    Vec2 const noPref{0.f, 0.f};
    Vec2 out{0.f, 0.f};
    float const g5 = GrownReach(5.f);
    CHECK(Near(g5, 10.f, 0.001f));
    CHECK(Near(GrownReach(16.f), CloudReach(CLOUD_DAMAGE_MS), 0.001f));  // capped at the full reach

    // Not in a cloud.
    std::vector<Cloud> const one{{{0.f, 0.f}, 5.f}};
    CHECK(EscapeSpot({7.f, 0.f}, one, farBoss, 0.f, noPref, room, out) == Escape::NotInCloud);  // 7 > 5 + 1
    CHECK(EscapeSpot({5.9f, 0.f}, one, farBoss, 0.f, noPref, room, out) == Escape::Clean);
    CHECK(Near(out.x, g5 + 3.f, 0.001f) && Near(out.y, 0.f, 0.001f));  // straight out to grown reach + 3

    // In-cloud: the result is >= grown reach + 3 from that centre and outside every cloud.
    std::vector<Cloud> const two{{{0.f, 0.f}, 6.f}, {{20.f, 20.f}, 4.f}};
    CHECK(EscapeSpot({1.f, 2.f}, two, farBoss, 0.f, noPref, room, out) == Escape::Clean);
    CHECK(Dist(out, two[0].p) >= GrownReach(6.f) + 3.f - 0.001f);
    CHECK(!InAnyCloud(out, two));

    // Bot on the centre: along preferDir (toward its own spot), else +x.
    CHECK(EscapeSpot({0.f, 0.f}, one, farBoss, 0.f, {0.f, -4.f}, room, out) == Escape::Clean);
    CHECK(Near(out.x, 0.f, 0.001f) && Near(out.y, -(g5 + 3.f), 0.001f));
    CHECK(EscapeSpot({0.f, 0.f}, one, farBoss, 0.f, noPref, room, out) == Escape::Clean);
    CHECK(Near(out.x, g5 + 3.f, 0.001f) && Near(out.y, 0.f, 0.001f));

    // A second cloud on the first radius: the next radius (+3) on the same bearing wins before any rotation.
    std::vector<Cloud> const nearBlock{{{0.f, 0.f}, 5.f}, {{13.f, 0.f}, 1.f}};  // covers 11..15 on +x
    CHECK(EscapeSpot({3.f, 0.f}, nearBlock, farBoss, 0.f, noPref, room, out) == Escape::Clean);
    CHECK(Near(out.y, 0.f, 0.001f) && Near(out.x, g5 + 6.f, 0.001f));  // 13 blocked (11..15), 16 clear
    CHECK(!InAnyCloud(out, nearBlock));

    // A wide block on +x rotates to +45.
    std::vector<Cloud> const blocked{{{0.f, 0.f}, 5.f}, {{17.f, 0.f}, 6.f}};
    CHECK(EscapeSpot({3.f, 0.f}, blocked, farBoss, 0.f, noPref, room, out) == Escape::Clean);
    CHECK(Near(std::atan2(out.y, out.x), 45.f * DEG, 0.001f) && !InAnyCloud(out, blocked));

    // The spray cone also blocks: boss at (-20, 0) facing +x; the first clean candidate is off-axis.
    CHECK(EscapeSpot({3.f, 0.f}, one, {-20.f, 0.f}, 0.0f, noPref, room, out) == Escape::Clean);
    CHECK(!InSprayCone({-20.f, 0.f}, 0.0f, out) && !InAnyCloud(out, one));

    // Spots more than R + 10 from the ring centre are rejected: a cloud on the ring edge sends the bot inward.
    std::vector<Cloud> const edge{{{40.f, 0.f}, 5.f}};
    CHECK(EscapeSpot({41.f, 0.f}, edge, farBoss, 0.f, noPref, room, out) == Escape::Clean);
    CHECK(Dist(out, room.c) <= room.r + ESCAPE_RING_SLACK + 0.001f);
    CHECK(EscapeSpotClear(out, edge, farBoss, 0.f, room));

    // Everything blocked: Blocked with the straight-out spot.
    std::vector<Cloud> const smother{{{0.f, 0.f}, 5.f}, {{0.f, 0.f}, 30.f}};
    CHECK(EscapeSpot({1.f, 0.f}, smother, farBoss, 0.f, noPref, room, out) == Escape::Blocked);

    // Deepest of two overlapping clouds wins.
    std::vector<Cloud> const overlap{{{0.f, 0.f}, 3.f}, {{2.f, 0.f}, 10.f}};
    CHECK(DeepestCloud({1.f, 0.f}, overlap) == 1);
    CHECK(DeepestCloud({50.f, 0.f}, overlap) == -1);
}

int main()
{
    TestRing();
    TestConeSafetyAtRest();
    TestConeSafetyInTransit();
    TestSeatFan();
    TestTrail();
    TestSimpleRules();
    TestInjection();
    TestRunAway();
    TestThreatAndCounts();
    TestFutureOccupancy();
    TestInjectionFeasibleSeated();
    TestEscapeSpot();
    if (g_fail)
        std::printf("%d check(s) failed\n", g_fail);
    return g_fail;
}
