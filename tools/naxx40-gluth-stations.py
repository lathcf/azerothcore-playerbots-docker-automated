#!/usr/bin/env python3
"""naxx40-gluth-stations.py — author the Naxx40 Gluth stations: the pull spot T, the zombie kite loop (centre K,
radius kiteR, N points), the healer / ranged stack points near T and the second catch spot (patch 0022, Gluth
strategy).

Needs a character (GM is fine) parked in Gluth's room on map 533, near his spawn (3283, -3157, 297.4), so the probe
has a path owner and the grids are loaded. Run from the overlay repo root:

  python3 tools/naxx40-gluth-stations.py gen > /tmp/nx40gl-probe.cmds
  bash -c 'mapfile -t C < /tmp/nx40gl-probe.cmds; WGCONSOLE_PUMP=0.4 python3 tools/wgconsole.py /tmp/nx40gl-probe.log "${C[@]}"'
  python3 tools/naxx40-gluth-stations.py pick /tmp/nx40gl-probe.log     # writes JSON + verify cmds + the C++ header
  bash -c 'mapfile -t C < /tmp/nx40gl-verify.cmds; WGCONSOLE_PUMP=1 python3 tools/wgconsole.py /tmp/nx40gl-verify.log "${C[@]}"'
  python3 tools/naxx40-gluth-stations.py verify /tmp/nx40gl-verify.log

`pick LOG --keep-stations` re-runs the same search with T, K and kiteR pinned to the stored JSON's (every constraint
still runs; it fails if they no longer pass or the loop / kite-healer spot does not reproduce): the pull-5 seat rework
and the pull-6 stacks were re-picked on the in-game-verified stations this way. A from-scratch `pick` may accept an
EARLIER K candidate than the verified one (under the pull-5 seat rule it took (3278.09, -3161.96), 10 y south).
`verify-cmds` rewrites the verify commands from the JSON alone. `pick` and `verify` take `--out-dir DIR` to
write/read the JSON, the header and the verify cmds in DIR instead of their repo paths (used by the self-test).

The probe grid is a 5 y grid over Gluth's spawn +- 75 at the room floor; every probe paths from the spawn, the
reachability source. A grid point is floor when its probe is REACHABLE, ends on the point and on the room floor, and is
4-connected to the source through floor points (BFS). A spot off the grid counts as floor when its nearest grid point
is; line of sight is sampled every 2 y on floor.

`pick` searches T over floor points >= 40 y from each zombie spawn point (largest minimum distance first), K over
floor points within 25 y of SPAWN_CENTROID (nearest first), kiteR in 12..16 (N = 8), and accepts the first
(T, K, kiteR) where all of these hold:
  T-spawn-dist  T is >= 40 y from every zombie spawn point
  T-open        T has 12 y of open floor around it
  room          (door fix, 2026-12-21) the catch spot obeys the door rule. The door rule: Gluth - Exit Door (gameobject
                181120) is a dynamic GO, so the probe floor map counts the corridor behind it as floor. A point must be
                >= DOOR_INSIDE = 3 y on T's side of the plane through EXIT_DOOR with normal unit(EXIT_DOOR - T) (slot
                circles included), and its segment to T must not cross that plane within DOOR_CROSS_CLEAR = 6 y of the
                door. Loop points (loop-floor), the kite-healer spot (kite-healer), both stacks and the TremorSpot
                (stacks) obey it too
  route         |K - T| >= 45 and the segment K -> T is floor in LOS (the cleanup route)
  loop-floor    the disc (K, kiteR + 4) is all floor, consecutive loop points are joined by floor in LOS, every slow
                station and K are floor
  kite-healer   a kite-healer spot exists OUTSIDE the loop, on the far side of K from T (pull-1 fix 1: standing on K
                put the kite healers inside the zombies' path): K + d*rot(u, theta), u = the unit vector T -> K, d in
                20..24 (ascending), theta in 0, +15, -15, +30, ... +-90 deg (in that order); the first spot that is
                floor with >= 3 y clearance, >= kiteR + 8 from K, within 36 y of every loop point (heal range),
                >= 10 y from each zombie spawn point, joined to every loop point by floor in LOS, and >= 35 y from T
  stacks        (pull-6 fix: two stack points replace the seat rings, which left most healers outside the one Tremor
                Totem's 30 y pulse) A point is allowed when it is floor with >= STACK_CLEAR = 5 y clearance (bots stand
                on a 2.5 y slot circle round it), joined to T by floor in LOS, >= 35 y from K, and >= ZOMBIE_PATH_CLEAR
                = 22 y from every zombie path and from the catch spot (pull 5: zombies aggro players within ~20 y as
                they pass). Zombie path i = the segment ZOMBIE_SPAWNS[i] -> E_i, E_i on that line 24 y short of T (he
                eats a zombie within ~23.5 y); the catch spot = T + 36 y toward ZOMBIE_SPAWNS[2]
                (Naxx40GluthRules::CatchSpot).
                Pull-8 fix (out of Terrifying Roar): Roar is a ROAR_RADIUS = 20 y fear from his centre and he stays
                within GLUTH_CHASE_STOP = 14 y of the MT holding him at T, so a bot >= 34 y from the MT is >= 20 y
                from him wherever he stands. Bots stand on a STACK_SLOT = 2 y slot circle round each stack point.
                HEALER_STACK: on a circle round T, radius STACK_FROM_T = 36 first, then 35.5, 36.5 (slots 34-38 y
                from T: >= 20 + 14, <= the 38 y heal range); on the first radius with an allowed sample (every
                0.5 deg), the middle of the LARGEST contiguous allowed arc (away from the spawns).
                RANGED_STACK: 5..8 y from HEALER_STACK (0.5 y / 0.5 deg samples) and 36..38 y from T (slots within the
                40 y ranged reach to his hitbox: 30 + his 12 y combat reach - 2), allowed as above;
                the sample furthest from the zombie paths and the catch spot (max of the smaller of the two), ties
                nearer T, then the earlier sample. The TremorSpot (the midpoint of HEALER_STACK and T) must obey the
                door rule.
                Door fix fallback: when no 36 y spot passes (the room's wall is ~33 y from T everywhere but through
                the door), the healer distance steps down 1 y at a time to STACK_FROM_T_MIN = 26 and the ranged stack
                is that distance .. 38 y from T; every other rule holds. `pick` prints a RELAXED line for each skipped
                distance with the rule that failed it, and the JSON's stackInfo.relaxed keeps them.
  catch2        (pull-9 fix; pull-13 fix: moved to the WEST spawn) the second catcher's spot: on the west spawn's line
                ZOMBIE_SPAWNS[1] -> T (CATCH2_CORNER; pull 13: catcher 0 holds the SE spawn alone with the threat
                handoff, and the west spawn's run passes ~23 y from K, outside the loop, with no catcher: 7 of the 8
                eats). The candidates are toward(T, spawn, d) for d from |T - spawn| - CATCH2_FROM_SPAWN (6 y) down to
                CATCH2_FROM_T (28 y) in 1 y steps, nearest the spawn first (the zombies spawn there and run this line
                to T, so it catches them as they appear); the first that is floor with >= CATCH2_CLEAR = 3 y
                clearance, joined by floor in LOS to the nearest loop point, >= CATCH2_FROM_T = 28 y from T (outside
                his 23.5 y eat radius with margin), >= 6 y from the spawn point, and obeys the door rule. The pull-9
                "floor LOS to the first catch spot" and "farther from T than the first catch spot" checks are gone:
                the first catch spot is on the SE line, a different corner, so neither relation means anything now.
If none passes it prints `FAIL <constraint> <best value>` for the furthest constraint any candidate reached, exits 1
and writes NOTHING. It never relaxes a constraint.
"""
import json
import math
import os
import re
import sys
from collections import deque

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JSON_NAME = "naxx40-gluth-stations.json"
HEADER_NAME = "Naxx40GluthStations.h"
JSON_OUT = os.path.join(ROOT, "tools", JSON_NAME)
HEADER_OUT = os.path.join(ROOT, "azerothcore-wotlk", "modules", "mod-playerbots", "src", "Ai", "Raid", "Naxx",
                          HEADER_NAME)
VERIFY_CMDS = "/tmp/nx40gl-verify.cmds"
VERIFY_CMDS_NAME = "nx40gl-verify.cmds"

MAP_ID = 533
FLOOR_Z = 297.42
SPAWN = (3283.09, -3156.96)              # Gluth's spawn: the grid centre and the reachability source
SOURCE = (SPAWN[0], SPAWN[1], FLOOR_Z)
GUESS = SPAWN
ZOMBIE_SPAWNS = [(3267.9, -3172.1), (3253.2, -3132.3), (3308.3, -3185.8)]
SPAWN_CENTROID = (3276.47, -3163.40)
SAME_FLOOR_DZ = 3.0
GRID_STEP = 5.0
GRID_HALF = 75.0
LOS_STEP = 2.0

START_ANGLE = 3.14159265                 # keep in sync with the PROVISIONAL header's LOOP; not searched
LOOP_N = 8
KITE_R_RANGE = range(12, 17)
T_SPAWN_MIN = 40.0
T_OPEN = 12.0
K_NEAR_CENTROID = 25.0
ROUTE_MIN = 45.0
LOOP_PAD = 4.0
ROAR_RADIUS = 20.0                       # pull-8 fix: Terrifying Roar's radius from his centre
GLUTH_CHASE_STOP = 14.0                  # 0.5 contact + his 12 y combat reach + the player's 1.5
STACK_FROM_T = 36.0                      # the preferred healer-stack distance from T (the MT's spot): out of Roar
STACK_FROM_T_MIN = 26                    # door fix: the fallback steps STACK_FROM_T down 1 y at a time to this
STACK_SLOT = 2.0                         # Naxx40GluthRules::STACK_SLOT_RADIUS
assert STACK_FROM_T - STACK_SLOT >= ROAR_RADIUS + GLUTH_CHASE_STOP
RANGED_FROM_HEALER = (5.0, 8.0)          # the ranged stack is this far from the healer stack ...
RANGED_MAX_FROM_T = 38.0                 # ... and from the healer stack's distance to this from T (its slots stay
                                         # within the 40 y ranged reach)
# Door fix (2026-12-21): Gluth - Exit Door (gameobject 181120, guid 65754) is a dynamic GO, so the probe floor map counts
# the corridor behind it as floor (the pull-8 stacks were 5.9 / 7.8 y past it). Every authored point must be
# >= DOOR_INSIDE on T's side of the door plane (the plane through the door, normal = unit(EXIT_DOOR - T)), slot circles
# included, and its segment to T must not cross that plane within DOOR_CROSS_CLEAR of the door.
EXIT_DOOR = (3339.2, -3100.6)
DOOR_INSIDE = 3.0
DOOR_CROSS_CLEAR = 6.0
RANGED_D_STEP = 0.5
ARC_SAMPLE_DEG = 0.5                     # the allowed-arc search samples each circle this finely
STACK_CLEAR = 5.0                        # floor clearance at a stack point (its slot circle is STACK_SLOT)
SEAT_FROM_K = 35.0
ZOMBIE_PATH_CLEAR = 22.0                 # pull-5 fix: zombie aggro (~20 y) + 2, from every zombie path and the catch spot
PATH_END_SHORT = 24.0                    # a zombie path ends this short of T (he eats within ~23.5 y)
CATCH_FROM_T, CATCH_CORNER = 36.0, 2     # Naxx40GluthRules::CatchSpot: T + 36 y toward ZOMBIE_SPAWNS[2]
KH_D_RANGE = range(20, 25)               # kite-healer spot: distance from K, ascending
KH_THETA_STEP, KH_THETA_MAX = 15, 90     # ... and its rotation off the T -> K bearing, 0, +15, -15, ... +-90
KH_CLEAR = 3.0                           # floor clearance at the spot
KH_OUTSIDE_LOOP = 8.0                    # >= kiteR + this from K
KH_HEAL_REACH = 36.0                     # every loop point within this (the small heals reach 40 y)
KH_FROM_SPAWN = 10.0                     # >= this from each zombie spawn point
KH_FROM_T = 35.0                         # >= this from T
CATCH2_CORNER = 1                        # pull-13 fix: the second catch spot is on ZOMBIE_SPAWNS[1]'s (west) line ...
CATCH2_FROM_SPAWN = 6.0                  # pull-9 fix: ... >= this from that spawn ...
CATCH2_CLEAR = 3.0                       # ... has this floor clearance ...
CATCH2_FROM_T = 28.0                     # ... and is >= this from T (eat radius 23.5 + margin)

DEG = math.pi / 180.0

PROBE_RE = re.compile(r"\.bgbots probe 533 (\S+) (\S+) (\S+) (\S+) (\S+) (\S+)")
VERDICT_RE = re.compile(
    r"probe: (?:(REACHABLE|BLOCKED) calc=\d type=0x[0-9a-f]+ points=(\d+) "
    r"end=\(([-\d.]+),([-\d.]+),([-\d.]+)\)|(NO GROUND|no loaded instance|no player))")


# ---------------------------------------------------------------- probe log

def parse(log_path):
    """Pair every sent probe with its verdict line, in order (same contract as the Grobbulus tool)."""
    text = open(log_path, "rb").read().decode("utf-8", "replace")
    cmds = [tuple(float(v) for v in m.groups()) for m in PROBE_RE.finditer(text) if ">>> SENDING" in
            text[max(0, m.start() - 20):m.start()]]
    verdicts = list(VERDICT_RE.finditer(text))
    if len(cmds) != len(verdicts):
        sys.exit(f"parse: {len(cmds)} probes sent but {len(verdicts)} verdicts — re-run with a larger WGCONSOLE_PUMP")
    out = []
    for c, v in zip(cmds, verdicts):
        if v.group(6) in ("no loaded instance", "no player"):
            sys.exit(f"parse: probe failed outright ({v.group(6)}) — is a character on map {MAP_ID}?")
        if v.group(6):
            out.append({"to": c[:3], "from": c[3:], "verdict": "NO GROUND", "points": 0, "end": c[:3]})
            continue
        out.append({"to": c[:3], "from": c[3:], "verdict": v.group(1), "points": int(v.group(2)),
                    "end": (float(v.group(3)), float(v.group(4)), float(v.group(5)))})
    return out


def grid_cells():
    k = int(GRID_HALF // GRID_STEP)
    return [(i, j) for i in range(-k, k + 1) for j in range(-k, k + 1)]


def probe_line(to):
    return (f".bgbots probe {MAP_ID} {to[0]:.2f} {to[1]:.2f} {to[2]:.2f} "
            f"{SOURCE[0]:.2f} {SOURCE[1]:.2f} {SOURCE[2]:.2f}")


def grid_lines():
    return [probe_line((GUESS[0] + i * GRID_STEP, GUESS[1] + j * GRID_STEP, FLOOR_Z)) for i, j in grid_cells()]


def cmd_gen():
    for line in grid_lines():
        print(line)


def probe_ok(r, p):
    return (r["verdict"] == "REACHABLE" and math.dist(r["end"][:2], p[:2]) < 1.5
            and abs(r["end"][2] - FLOOR_Z) < SAME_FLOOR_DZ)


# ---------------------------------------------------------------- floor map

class Floor:
    """floor: {cell: z} for every probe-floor grid point; blocked: probed cells that are not floor. Reachable =
    floor cells 4-connected (BFS) to a floor cell within GRID_STEP of the source."""

    def __init__(self, floor, blocked):
        self.floor = dict(floor)
        self.blocked_cells = set(blocked)
        self.blocked = [self.pos(c) for c in sorted(self.blocked_cells)]
        seeds = [c for c in self.floor if math.dist(self.pos(c), SOURCE[:2]) <= GRID_STEP]
        self.reach = set(seeds)
        q = deque(seeds)
        while q:
            i, j = q.popleft()
            for n in ((i + 1, j), (i - 1, j), (i, j + 1), (i, j - 1)):
                if n in self.floor and n not in self.reach:
                    self.reach.add(n)
                    q.append(n)
        self.points = [(*self.pos(c), self.floor[c]) for c in sorted(self.reach)]

    @classmethod
    def from_results(cls, results):
        floor, blocked = {}, []
        for r in results:
            cell = cls.cell(r["to"])
            if probe_ok(r, r["to"]):
                floor[cell] = r["end"][2]
            else:
                blocked.append(cell)
        return cls(floor, blocked)

    @staticmethod
    def cell(p):
        return (round((p[0] - GUESS[0]) / GRID_STEP), round((p[1] - GUESS[1]) / GRID_STEP))

    @staticmethod
    def pos(c):
        return (GUESS[0] + c[0] * GRID_STEP, GUESS[1] + c[1] * GRID_STEP)

    def on_floor(self, p):
        return self.cell(p) in self.reach

    def z_at(self, p):
        return self.floor.get(self.cell(p), FLOOR_Z)

    def clearance(self, p):
        return min((math.dist(p[:2], b) for b in self.blocked), default=math.inf)

    def line_of_floor(self, a, b):
        steps = max(1, int(math.dist(a[:2], b[:2]) / LOS_STEP))
        return all(self.on_floor((a[0] + (b[0] - a[0]) * t / steps, a[1] + (b[1] - a[1]) * t / steps))
                   for t in range(steps + 1))

    def to_json(self):
        return {"origin": list(GUESS), "step": GRID_STEP,
                "floor": [[c[0], c[1], round(z, 2)] for c, z in sorted(self.floor.items())],
                "blocked": [list(c) for c in sorted(self.blocked_cells)]}

    @classmethod
    def from_json(cls, g):
        if tuple(g["origin"]) != GUESS or g["step"] != GRID_STEP:
            sys.exit("verify: the JSON's grid origin/step differ from this tool's — re-run pick")
        return cls({(c[0], c[1]): c[2] for c in g["floor"]}, [tuple(c) for c in g["blocked"]])


# ---------------------------------------------------------------- geometry (ported from Naxx40GluthRules.h)

def loop_point(loop, i):
    a = loop["startAngle"] - i * 2.0 * math.pi / loop["n"]
    return (loop["c"][0] + loop["r"] * math.cos(a), loop["c"][1] + loop["r"] * math.sin(a))


def slow_station(loop, k):
    """Even k (Earthbind) at kiteR / 2 inside the loop; odd k (Frost Trap, fires within ~2.5 y) ON the loop."""
    s = loop["startAngle"] + k * math.pi / 2.0
    h = loop["r"] / 2.0 if k % 2 == 0 else loop["r"]
    return (loop["c"][0] + h * math.cos(s), loop["c"][1] + h * math.sin(s))


def seg_dist(p, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    ll = dx * dx + dy * dy
    u = 0.0 if ll <= 0.0 else max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / ll))
    return math.dist(p, (a[0] + u * dx, a[1] + u * dy))


def toward(t, c, d):
    """The point d from t toward c (t itself when they coincide)."""
    ll = math.dist(t, c)
    return t if ll <= 0.0 else (t[0] + d * (c[0] - t[0]) / ll, t[1] + d * (c[1] - t[1]) / ll)


def zombie_paths(t):
    """Pull-5 fix: each spawn's run to T, from the spawn point to the point PATH_END_SHORT short of T."""
    return [(z, toward(t, z, PATH_END_SHORT)) for z in ZOMBIE_SPAWNS]


def catch_spot(t):
    return toward(t, ZOMBIE_SPAWNS[CATCH_CORNER], CATCH_FROM_T)


def door_past(t, p):
    """How far p lies past the exit door's plane (negative = on T's side)."""
    dd = math.dist(t, EXIT_DOOR)
    n = ((EXIT_DOOR[0] - t[0]) / dd, (EXIT_DOOR[1] - t[1]) / dd)
    return (p[0] - EXIT_DOOR[0]) * n[0] + (p[1] - EXIT_DOOR[1]) * n[1]


def door_ok(t, p, pad=0.0):
    """Door fix: p (with a slot circle of radius pad round it) is >= DOOR_INSIDE on T's side of the door plane, and the
    segment p -> T does not cross the plane within DOOR_CROSS_CLEAR of the door."""
    if door_past(t, p) + pad > -DOOR_INSIDE:
        return False
    a, b = door_past(t, t), door_past(t, p)
    if (a > 0.0) != (b > 0.0):                         # crosses the plane (never true once the first test passed)
        u = a / (a - b)
        x = (t[0] + u * (p[0] - t[0]), t[1] + u * (p[1] - t[1]))
        if math.dist(x, EXIT_DOOR) < DOOR_CROSS_CLEAR:
            return False
    return True


def path_dist(t, p):
    return min(seg_dist(p, a, b) for a, b in zombie_paths(t))


def catch2_fails(floor, t, loop, p):
    """Number of catch2 sub-checks the spot p fails (0 = acceptable)."""
    pts = [loop_point(loop, i) for i in range(loop["n"])]
    near = min(pts, key=lambda q: math.dist(q, p))
    bad = 0
    bad += 0 if floor.on_floor(p) and floor.clearance(p) >= CATCH2_CLEAR else 1
    bad += 0 if floor.line_of_floor(p, near) else 1
    bad += 0 if math.dist(p, t) >= CATCH2_FROM_T - 1e-6 else 1
    bad += 0 if math.dist(p, ZOMBIE_SPAWNS[CATCH2_CORNER]) >= CATCH2_FROM_SPAWN - 1e-6 else 1
    bad += 0 if door_ok(t, p) else 1
    return bad


def pick_catch_spot2(floor, t, loop):
    """(spot, 0) for the first acceptable second catch spot, nearest the west spawn first; else (None, fewest
    failures)."""
    c = ZOMBIE_SPAWNS[CATCH2_CORNER]
    d = math.dist(t, c) - CATCH2_FROM_SPAWN
    fewest = 99
    while d >= CATCH2_FROM_T - 1e-6:
        p = toward(t, c, d)
        bad = catch2_fails(floor, t, loop, p)
        if not bad:
            return p, 0
        fewest = min(fewest, bad)
        d -= 1.0
    return None, fewest


def stack_ok(floor, t, k, p):
    return (floor.on_floor(p) and floor.clearance(p) >= STACK_CLEAR and floor.line_of_floor(t, p)
            and math.dist(p, k) >= SEAT_FROM_K and path_dist(t, p) >= ZOMBIE_PATH_CLEAR
            and math.dist(p, catch_spot(t)) >= ZOMBIE_PATH_CLEAR and door_ok(t, p, STACK_SLOT))


def ring_point(t, radius, deg):
    return (t[0] + radius * math.cos(deg * DEG), t[1] + radius * math.sin(deg * DEG))


def largest_arc(floor, t, k, radius):
    """(start_deg, span_deg) of the largest contiguous run of allowed samples on the circle (radius) around T, the
    earliest start on a tie; span 360 = the whole circle; None = no allowed sample."""
    n = int(round(360.0 / ARC_SAMPLE_DEG))
    ok = [stack_ok(floor, t, k, ring_point(t, radius, i * ARC_SAMPLE_DEG)) for i in range(n)]
    if all(ok):
        return 0.0, 360.0
    if not any(ok):
        return None
    first_bad = ok.index(False)
    best_start, best_len, run_start, run_len = 0, 0, None, 0
    for j in range(1, n + 1):                      # walk once round, starting just after a blocked sample
        i = (first_bad + j) % n
        if ok[i]:
            if run_start is None:
                run_start, run_len = i, 0
            run_len += 1
            if run_len > best_len or (run_len == best_len and run_start < best_start):
                best_start, best_len = run_start, run_len
        else:
            run_start = None
    return best_start * ARC_SAMPLE_DEG, (best_len - 1) * ARC_SAMPLE_DEG


def pick_healer_stack(floor, t, k, radius):
    """(point, arc) for the healer stack on the circle (radius) round T: the middle of the largest allowed arc;
    (None, None) when the circle has no allowed sample. The middle of a contiguous run of allowed samples is itself a
    sample of that run (it is snapped to the sample grid), so it is allowed."""
    arc = largest_arc(floor, t, k, float(radius))
    if arc is None:
        return None, None
    start, span = arc
    mid = start + round(span / 2.0 / ARC_SAMPLE_DEG) * ARC_SAMPLE_DEG
    p = ring_point(t, float(radius), mid % 360.0)
    return (p, arc) if stack_ok(floor, t, k, p) else (None, None)


def tremor_spot(h, t):
    """Naxx40GluthRules::TremorSpot: the midpoint of the healer stack and T."""
    return ((h[0] + t[0]) / 2.0, (h[1] + t[1]) / 2.0)


def zombie_room(t, p):
    """The smaller of p's distance to the nearest zombie path and to the catch spot."""
    return min(path_dist(t, p), math.dist(p, catch_spot(t)))


def pick_ranged_stack(floor, t, k, h, min_from_t):
    """The ranged stack: RANGED_FROM_HEALER from the healer stack h and min_from_t..RANGED_MAX_FROM_T from T, allowed;
    the sample with the most zombie room, ties nearer T, then the earlier sample (d ascending, then angle). None =
    none."""
    best, best_key = None, None
    d = RANGED_FROM_HEALER[0]
    while d <= RANGED_FROM_HEALER[1] + 1e-6:
        for i in range(int(round(360.0 / ARC_SAMPLE_DEG))):
            p = ring_point(h, d, i * ARC_SAMPLE_DEG)
            if not min_from_t <= math.dist(p, t) <= RANGED_MAX_FROM_T or not stack_ok(floor, t, k, p):
                continue
            key = (-round(zombie_room(t, p), 3), round(math.dist(p, t), 3))
            if best_key is None or key < best_key:
                best, best_key = p, key
        d += RANGED_D_STEP
    return best


# ---------------------------------------------------------------- constraint model

STAGES = ["T-spawn-dist", "T-open", "room", "route", "loop-floor", "kite-healer", "stacks", "catch2"]
BETTER_HIGH = {"T-spawn-dist", "T-open", "route"}   # the others report a failure COUNT (lower is better; "room"
                                                    # reports the catch spot's door_past)


def make_loop(k, r):
    return {"c": [k[0], k[1]], "r": float(r), "n": LOOP_N, "startAngle": START_ANGLE}


def check_loop(floor, k, r, t=None):
    """Failure count for the loop around K: disc (K, r + LOOP_PAD), chords, slow stations, K itself, and (given T) the
    door rule for every loop point."""
    loop = make_loop(k, r)
    bad = 0
    ext = r + LOOP_PAD
    for (x, y, _z) in [(*floor.pos(c), 0) for c in floor.blocked_cells]:
        if math.dist((x, y), k) <= ext:
            bad += 1
    steps = int(ext // 2.5)
    for ring_r in range(1, steps + 1):
        rr = ring_r * 2.5
        for a in range(0, 360, 15):
            if not floor.on_floor((k[0] + rr * math.cos(a * DEG), k[1] + rr * math.sin(a * DEG))):
                bad += 1
    pts = [loop_point(loop, i) for i in range(LOOP_N)]
    for i in range(LOOP_N):
        if not floor.line_of_floor(pts[i], pts[(i + 1) % LOOP_N]):
            bad += 1
    if t is not None:
        bad += sum(0 if door_ok(t, q) else 1 for q in pts)
    bad += sum(0 if floor.on_floor(slow_station(loop, s)) else 1 for s in range(4))
    bad += 0 if floor.on_floor(k) else 1
    return bad


def kite_healer_thetas():
    out = [0]
    for a in range(KH_THETA_STEP, KH_THETA_MAX + 1, KH_THETA_STEP):
        out += [a, -a]
    return out


def kite_healer_fails(floor, t, k, r, p):
    """Number of kite-healer sub-checks the spot p fails for (T, K, kiteR); 0 = acceptable."""
    loop = make_loop(k, r)
    pts = [loop_point(loop, i) for i in range(LOOP_N)]
    bad = 0
    bad += 0 if floor.on_floor(p) and floor.clearance(p) >= KH_CLEAR else 1
    bad += 0 if math.dist(p, k) >= r + KH_OUTSIDE_LOOP else 1
    bad += 0 if max(math.dist(p, q) for q in pts) <= KH_HEAL_REACH else 1
    bad += 0 if min(math.dist(p, z) for z in ZOMBIE_SPAWNS) >= KH_FROM_SPAWN else 1
    bad += sum(0 if floor.line_of_floor(p, q) else 1 for q in pts)
    bad += 0 if math.dist(p, t) >= KH_FROM_T else 1
    bad += 0 if door_ok(t, p) else 1
    return bad


def pick_kite_healer(floor, t, k, r):
    """(spot, 0) for the first acceptable kite-healer spot in search order, else (None, fewest sub-check failures)."""
    dk = math.dist(t, k)
    if dk <= 0.0:
        return None, 99
    u = ((k[0] - t[0]) / dk, (k[1] - t[1]) / dk)
    fewest = 99
    for theta in kite_healer_thetas():
        c, s = math.cos(theta * DEG), math.sin(theta * DEG)
        v = (u[0] * c - u[1] * s, u[0] * s + u[1] * c)
        for d in KH_D_RANGE:
            p = (k[0] + d * v[0], k[1] + d * v[1])
            bad = kite_healer_fails(floor, t, k, r, p)
            if not bad:
                return p, 0
            fewest = min(fewest, bad)
    return None, fewest


def stack_distances():
    """STACK_FROM_T, then (door fix fallback) 1 y less each step down to STACK_FROM_T_MIN."""
    return [float(d) for d in range(int(STACK_FROM_T), STACK_FROM_T_MIN - 1, -1)]


def check_stacks(floor, t, k):
    """Failure count for (T, K), the two points and the stack info. The healer stack goes on the first distance of
    stack_distances() where the healer stack, the ranged stack (that distance .. RANGED_MAX_FROM_T from T) and the
    TremorSpot all pass; every skipped distance is recorded with the rule that failed it ("relaxed"). The count is
    3 (no distance had a healer stack), 2 (none had a ranged stack) or 1 (every TremorSpot failed the door rule)."""
    relaxed, bad = [], 3
    for dist in stack_distances():
        healer, h_arc = pick_healer_stack(floor, t, k, dist)
        if healer is None:
            relaxed.append([dist, "healer: no allowed sample"])
            continue
        ranged = pick_ranged_stack(floor, t, k, healer, dist)
        if ranged is None:
            relaxed.append([dist, "ranged: no allowed sample"])
            bad = min(bad, 2)
            continue
        if not door_ok(t, tremor_spot(healer, t)):
            relaxed.append([dist, "tremor: door"])
            bad = 1
            continue
        info = {"healerRadius": dist, "healerArc": [round(v, 1) for v in h_arc],
                "healerFromT": round(math.dist(healer, t), 2), "rangedFromT": round(math.dist(ranged, t), 2),
                "rangedFromHealer": round(math.dist(ranged, healer), 2),
                "minPathDist": round(min(path_dist(t, p) for p in (healer, ranged)), 2),
                "minCatchDist": round(min(math.dist(p, catch_spot(t)) for p in (healer, ranged)), 2),
                "doorPast": [round(door_past(t, p), 2) for p in (healer, ranged, tremor_spot(healer, t))],
                "relaxed": relaxed}
        return 0, healer, ranged, info
    return bad, None, None, None


def search(floor, pin=None):
    """Returns (state, fails). state None => fails = [(constraint, best value)] for the furthest stage reached.
    pin = (T, K, kiteR) restricts the candidates to those stations (--keep-stations); every constraint still runs."""
    best = {"stage": -1, "value": 0.0}

    def note(stage, value):
        s = STAGES.index(stage)
        if s > best["stage"]:
            best.update(stage=s, value=value)
        elif s == best["stage"]:
            if (stage in BETTER_HIGH and value > best["value"]) or (stage not in BETTER_HIGH and
                                                                   value < best["value"]):
                best["value"] = value

    pts = [(p[0], p[1]) for p in floor.points]
    spawn_d = {p: min(math.dist(p, z) for z in ZOMBIE_SPAWNS) for p in pts}
    best_sd = max(spawn_d.values(), default=0.0)
    note("T-spawn-dist", best_sd)
    t_cands = sorted((p for p in pts if spawn_d[p] >= T_SPAWN_MIN), key=lambda p: -spawn_d[p])
    if pin:
        t_cands = [p for p in t_cands if math.dist(p, pin[0]) < 0.01]
    open_t = []
    for p in t_cands:
        cl = floor.clearance(p)
        if cl >= T_OPEN:
            open_t.append(p)
        else:
            note("T-open", cl)
    k_cands = sorted((p for p in pts if math.dist(p, SPAWN_CENTROID) <= K_NEAR_CENTROID),
                     key=lambda p: math.dist(p, SPAWN_CENTROID))
    if pin:
        k_cands = [p for p in k_cands if math.dist(p, pin[1]) < 0.01]
    r_range = [r for r in KITE_R_RANGE if not pin or r == pin[2]]
    loop_bad = {}
    for t in open_t:
        if not door_ok(t, catch_spot(t)):
            note("room", door_past(t, catch_spot(t)))
            continue
        for k in k_cands:
            d = math.dist(t, k)
            if d < ROUTE_MIN:
                note("route", d)
                continue
            if not floor.line_of_floor(k, t):
                note("route", ROUTE_MIN - 1.0)   # the length held, the line did not: rank below nothing better
                continue
            stack_bad, healer, ranged, stack_info = None, None, None, None
            for r in r_range:
                if (t, k, r) not in loop_bad:
                    loop_bad[(t, k, r)] = check_loop(floor, k, r, t)
                lb = loop_bad[(t, k, r)]
                if lb:
                    note("loop-floor", lb)
                    continue
                kh, kh_bad = pick_kite_healer(floor, t, k, r)
                if kh is None:
                    note("kite-healer", kh_bad)
                    continue
                if stack_bad is None:
                    stack_bad, healer, ranged, stack_info = check_stacks(floor, t, k)
                if stack_bad:
                    note("stacks", stack_bad)
                    continue
                c2, c2_bad = pick_catch_spot2(floor, t, make_loop(k, r))
                if c2 is None:
                    note("catch2", c2_bad)
                    continue
                st = {"floorZ": FLOOR_Z, "T": list(t), "K": list(k), "loop": make_loop(k, r),
                      "spawnCentroid": list(SPAWN_CENTROID), "kiteHealer": list(kh),
                      "healerStack": list(healer), "rangedStack": list(ranged), "stackInfo": stack_info,
                      "catchSpot2": list(c2),
                      "grid": floor.to_json()}
                return st, []
    return None, [(STAGES[best["stage"]], best["value"])] if best["stage"] >= 0 else [("T-spawn-dist", 0.0)]


def check_all(floor, st):
    """Every constraint re-checked from the JSON state; returns [(constraint, value)] for failures."""
    fails = []
    t, k, loop = tuple(st["T"]), tuple(st["K"]), st["loop"]
    sd = min(math.dist(t, z) for z in ZOMBIE_SPAWNS)
    if sd < T_SPAWN_MIN:
        fails.append(("T-spawn-dist", sd))
    if floor.clearance(t) < T_OPEN or not floor.on_floor(t):
        fails.append(("T-open", floor.clearance(t)))
    d = math.dist(t, k)
    if d < ROUTE_MIN or not floor.line_of_floor(k, t):
        fails.append(("route", d))
    if not door_ok(t, catch_spot(t)):
        fails.append(("room", door_past(t, catch_spot(t))))
    lb = check_loop(floor, k, loop["r"], t)
    if lb:
        fails.append(("loop-floor", float(lb)))
    khb = kite_healer_fails(floor, t, k, loop["r"], tuple(st["kiteHealer"]))
    if khb:
        fails.append(("kite-healer", float(khb)))
    sb, healer, ranged, _ = check_stacks(floor, t, k)
    if sb:
        fails.append(("stacks", float(sb)))
    else:
        moved = max(math.dist(tuple(st["healerStack"]), healer), math.dist(tuple(st["rangedStack"]), ranged))
        if moved > 0.01:
            fails.append(("stacks-stale", moved))
    c2b = catch2_fails(floor, t, loop, tuple(st["catchSpot2"]))
    if c2b:
        fails.append(("catch2", float(c2b)))
    c2, _ = pick_catch_spot2(floor, t, loop)
    if c2 is not None and math.dist(c2, tuple(st["catchSpot2"])) > 0.01:
        fails.append(("catch2-stale", math.dist(c2, tuple(st["catchSpot2"]))))
    return fails


# ---------------------------------------------------------------- output

def render_header(st, provisional=False):
    t, k, loop = st["T"], st["K"], st["loop"]
    sc = st["spawnCentroid"]
    kh = st["kiteHealer"]
    lines = [
        "// GENERATED by tools/naxx40-gluth-stations.py — do not hand-edit.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "#include \"Naxx40GluthRules.h\"",
        "",
        "namespace Naxx40GluthStations",
        "{",
        f"    constexpr bool PROVISIONAL = {'true' if provisional else 'false'};",
        "    // Pull spot (the drop from the pipe).",
        f"    constexpr Naxx40GluthRules::Vec2 T = {{ {t[0]:.2f}f, {t[1]:.2f}f }};",
        "    // Kite loop: centre K, radius, point count, angle of point 0 (points run clockwise, decreasing angle).",
        f"    constexpr Naxx40GluthRules::Loop LOOP = {{ {{{loop['c'][0]:.2f}f, {loop['c'][1]:.2f}f}}, "
        f"{loop['r']:.1f}f, {loop['n']}, {loop['startAngle']:.8f}f }};",
        f"    constexpr Naxx40GluthRules::Vec2 SPAWN_CENTROID = {{ {sc[0]:.2f}f, {sc[1]:.2f}f }};",
        "    // Kite healers: outside the loop, on the far side of K from T, every loop point in heal range.",
        f"    constexpr Naxx40GluthRules::Vec2 KITE_HEALER_SPOT = {{ {kh[0]:.2f}f, {kh[1]:.2f}f }};",
        f"    constexpr float FLOOR_Z = {st['floorZ']:.2f}f;",
    ]
    hs = st.get("healerStack") or [0.0, 0.0]
    rs = st.get("rangedStack") or [0.0, 0.0]
    si = st.get("stackInfo") or {}
    d = si.get("healerRadius", STACK_FROM_T)
    if d >= STACK_FROM_T:
        lines += [
            "    // Stacks (bots stand on a 2 y slot circle round each), out of Terrifying Roar (pull-8 fix): healers 36 y",
            "    // from T, ranged 36-38 y from T and 5-8 y from the healer stack, so every slot is >= 34 y (Roar 20 + chase",
            "    // stop 14) from the MT at T; both >= 22 y from the zombie paths and the catch spot, and >= 3 y inside the",
            "    // exit door.",
        ]
    else:
        lines += [
            f"    // Stacks (bots stand on a 2 y slot circle round each): healers {d:.0f} y from T, ranged {d:.0f}-38 y from T",
            "    // and 5-8 y from the healer stack; both >= 22 y from the zombie paths and the catch spot, and >= 3 y inside",
            "    // the exit door. No 36 y spot (Roar 20 + chase stop 14 + slot 2) fits inside the room, so the slots are",
            f"    // {d - STACK_SLOT:.0f} y or more from T, not 34.",
        ]
    lines += [
        f"    constexpr Naxx40GluthRules::Vec2 HEALER_STACK = {{ {hs[0]:.2f}f, {hs[1]:.2f}f }};",
        f"    constexpr Naxx40GluthRules::Vec2 RANGED_STACK = {{ {rs[0]:.2f}f, {rs[1]:.2f}f }};",
    ]
    c2 = st.get("catchSpot2") or [0.0, 0.0]
    lines += [
        "    // Pull-13 fix: the second catcher's spot, on the WEST spawn's line to T nearest the spawn (>= 6 y from it).",
        f"    constexpr Naxx40GluthRules::Vec2 CATCH_SPOT_2 = {{ {c2[0]:.2f}f, {c2[1]:.2f}f }};",
    ]
    lines += ["}", ""]
    return "\n".join(lines)


def report_fails(fails):
    for c, d in fails:
        print(f"FAIL {c} {d:.2f}")
    sys.exit(1)


def out_paths(out_dir):
    if out_dir:
        return (os.path.join(out_dir, JSON_NAME), os.path.join(out_dir, HEADER_NAME),
                os.path.join(out_dir, VERIFY_CMDS_NAME))
    return JSON_OUT, HEADER_OUT, VERIFY_CMDS


def verify_spots(st):
    loop = st["loop"]
    spots = [("T", tuple(st["T"])), ("K", tuple(st["K"]))]
    spots += [(f"loop{i}", loop_point(loop, i)) for i in range(loop["n"])]
    spots += [(f"slow{s}", slow_station(loop, s)) for s in range(4)]
    spots += [("kiteHealer", tuple(st["kiteHealer"]))]
    spots += [("healerStack", tuple(st["healerStack"])), ("rangedStack", tuple(st["rangedStack"]))]
    spots += [("tremorSpot", tremor_spot(tuple(st["healerStack"]), tuple(st["T"])))]
    if "catchSpot2" in st:
        spots += [("catchSpot2", tuple(st["catchSpot2"]))]
    return spots


def write_verify_cmds(path, floor, st):
    with open(path, "w") as f:
        f.write("\n".join(probe_line((p[0], p[1], floor.z_at(p))) for _, p in verify_spots(st)) + "\n")


def load_state(json_path):
    st = json.load(open(json_path))
    if "kiteHealer" not in st:
        sys.exit(f"{json_path} predates the kite-healer spot — re-run pick on the cached probe log")
    if "healerStack" not in st and "ranged" not in st:
        sys.exit(f"{json_path} has neither stacks nor seats — re-run pick on the cached probe log")
    return st


def cmd_pick(log_path, out_dir, keep_stations=False):
    results = parse(log_path)
    parsed = {Floor.cell(r["to"]) for r in results}
    expected = set(grid_cells())
    if not expected <= parsed:
        print(f"FAIL probe-log-incomplete {len(parsed & expected)}/{len(expected)}")
        sys.exit(1)
    floor = Floor.from_results(results)
    if not floor.reach:
        print("FAIL source-floor 0.00")
        sys.exit(1)
    json_out, header_out, verify_cmds = out_paths(out_dir)
    pin = None
    if keep_stations:
        old = load_state(json_out)
        pin = (tuple(old["T"]), tuple(old["K"]), int(round(old["loop"]["r"])))
    st, fails = search(floor, pin)
    if st is None:
        report_fails(fails)
    if pin and (st["kiteHealer"] != old["kiteHealer"] or st["loop"] != old["loop"]):
        print("FAIL keep-stations the pinned stations did not reproduce the stored loop / kite-healer spot")
        sys.exit(1)

    header = render_header(st)
    with open(json_out, "w") as f:
        json.dump(st, f, indent=2)
    with open(header_out, "w") as f:
        f.write(header)
    write_verify_cmds(verify_cmds, floor, st)

    print(f"T=({st['T'][0]:.2f}, {st['T'][1]:.2f}) K=({st['K'][0]:.2f}, {st['K'][1]:.2f}) "
          f"kiteR={st['loop']['r']:.0f} N={st['loop']['n']} "
          f"kiteHealer=({st['kiteHealer'][0]:.2f}, {st['kiteHealer'][1]:.2f})")
    si = st["stackInfo"]
    hs, rs = st["healerStack"], st["rangedStack"]
    print(f"stacks: healer ({hs[0]:.2f}, {hs[1]:.2f}) {si['healerFromT']:.2f} y from T (r={si['healerRadius']}, "
          f"arc start={si['healerArc'][0]} span={si['healerArc'][1]} deg); ranged ({rs[0]:.2f}, {rs[1]:.2f}) "
          f"{si['rangedFromT']:.2f} y from T, {si['rangedFromHealer']:.2f} y from the healer stack; "
          f"min stack-to-path {si['minPathDist']:.2f} y, min stack-to-catch-spot {si['minCatchDist']:.2f} y; "
          f"door_past healer/ranged/tremor {si['doorPast']}")
    for dist, why in si["relaxed"]:
        print(f"RELAXED STACK_FROM_T {dist:.0f}: {why}")
    c2 = st["catchSpot2"]
    print(f"catchSpot2 ({c2[0]:.2f}, {c2[1]:.2f}) {math.dist(c2, st['T']):.2f} y from T, "
          f"{math.dist(c2, ZOMBIE_SPAWNS[CATCH2_CORNER]):.2f} y from the west spawn, "
          f"{math.dist(c2, catch_spot(tuple(st['T']))):.2f} y from the first catch spot, door_past "
          f"{door_past(tuple(st['T']), c2):.2f}")
    print(f"wrote {json_out}, {header_out} and {verify_cmds} ({len(verify_spots(st))} probes)\n")
    print(header)


def cmd_verify(log_path, out_dir):
    json_out, _, _ = out_paths(out_dir)
    if not os.path.exists(json_out):
        sys.exit(f"verify: {json_out} missing — run pick first")
    st = load_state(json_out)
    floor = Floor.from_json(st["grid"])
    results = parse(log_path)
    spots = verify_spots(st)
    if len(results) != len(spots):
        sys.exit(f"verify: {len(results)} probe results for {len(spots)} spots — re-run the verify commands")
    bad = 0
    for (label, p), r in zip(spots, results):
        if math.dist(r["to"][:2], p[:2]) > 0.1:
            print(f"FAIL probe-mismatch {label} {math.dist(r['to'][:2], p[:2]):.2f}  "
                  f"(probed ({r['to'][0]:.2f}, {r['to'][1]:.2f}), spot ({p[0]:.2f}, {p[1]:.2f}) — stale verify log?)")
            bad += 1
            continue
        if not probe_ok(r, p):
            print(f"source -> {label} ({p[0]:.2f}, {p[1]:.2f}): {r['verdict']} points={r['points']}  <-- NOT REACHABLE")
            bad += 1
    print(f"exact-spot probes: {len(spots) - bad}/{len(spots)} reachable")
    fails = check_all(floor, st)
    for c, d in fails:
        print(f"FAIL {c} {d:.2f}")
    if not fails:
        print("constraints: all hold")
    if bad or fails:
        sys.exit(1)
    print("OK")


def cmd_verify_cmds(out_dir):
    json_out, _, verify_cmds = out_paths(out_dir)
    if not os.path.exists(json_out):
        sys.exit(f"verify-cmds: {json_out} missing — run pick first")
    st = load_state(json_out)
    floor = Floor.from_json(st["grid"])
    write_verify_cmds(verify_cmds, floor, st)
    print(f"wrote {verify_cmds} ({len(verify_spots(st))} probes)")


def cmd_selftest_log(radius, log_path, cmds_path):
    """Hidden: answer every probe command (the gen grid, or the lines of `cmds_path`) as a flat open disc of
    `radius` around the spawn would, in wgconsole.py's log format."""
    lines = open(cmds_path).read().split("\n") if cmds_path else grid_lines()
    out = ["selftest log (synthetic disc)"]
    for line in lines:
        m = PROBE_RE.search(line)
        if not m:
            continue
        x, y, z, sx, sy, sz = (float(v) for v in m.groups())
        out.append(f">>> SENDING: {line}")
        if math.dist((x, y), GUESS) <= radius:
            out.append(f"probe: REACHABLE calc=1 type=0x1 points=4 end=({x:.1f},{y:.1f},{FLOOR_Z:.1f})")
        else:
            out.append(f"probe: BLOCKED calc=1 type=0x4 points=2 end=({sx:.1f},{sy:.1f},{sz:.1f})")
    with open(log_path, "w") as f:
        f.write("\n".join(out) + "\n")


def main(argv):
    out_dir = None
    if "--out-dir" in argv:
        k = argv.index("--out-dir")
        if k + 1 >= len(argv):
            sys.exit(__doc__)
        out_dir = argv[k + 1]
        argv = argv[:k] + argv[k + 2:]
    if len(argv) >= 2 and argv[1] == "gen":
        cmd_gen()
    elif len(argv) in (3, 4) and argv[1] == "pick" and (len(argv) == 3 or argv[3] == "--keep-stations"):
        cmd_pick(argv[2], out_dir, len(argv) == 4)
    elif len(argv) == 3 and argv[1] == "verify":
        cmd_verify(argv[2], out_dir)
    elif len(argv) == 2 and argv[1] == "verify-cmds":
        cmd_verify_cmds(out_dir)
    elif len(argv) in (4, 5) and argv[1] == "--selftest-log":
        cmd_selftest_log(float(argv[2]), argv[3], argv[4] if len(argv) == 5 else None)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
