#!/usr/bin/env python3
"""naxx40-grobbulus-stations.py — author the Naxx40 Grobbulus kite ring (centre C, radius R, N points) and the
Mutagen Injection spots (patch 0022, spec 2026-11-02 §3.4 / §5).

Needs a character (GM is fine) parked in Grobbulus's room on map 533, around (3281, -3310, 292.6), so the probe has
a path owner and the grids are loaded. Run from the overlay repo root:

  python3 tools/naxx40-grobbulus-stations.py gen > /tmp/nx40gb-probe.cmds
  bash -c 'mapfile -t C < /tmp/nx40gb-probe.cmds; WGCONSOLE_PUMP=0.4 python3 tools/wgconsole.py /tmp/nx40gb-probe.log "${C[@]}"'
  python3 tools/naxx40-grobbulus-stations.py pick /tmp/nx40gb-probe.log     # writes JSON + verify cmds + the C++ header
  bash -c 'mapfile -t C < /tmp/nx40gb-verify.cmds; WGCONSOLE_PUMP=1 python3 tools/wgconsole.py /tmp/nx40gb-verify.log "${C[@]}"'
  python3 tools/naxx40-grobbulus-stations.py verify /tmp/nx40gb-verify.log

Without a re-pick (the probe log is not kept), `verify-cmds` rewrites the verify commands from the JSON alone, e.g.
after this tool gained the wake spots (ruling R22, 2026-11-14):
  python3 tools/naxx40-grobbulus-stations.py verify-cmds                    # writes /tmp/nx40gb-verify.cmds

`pick` and `verify` take `--out-dir DIR` to write/read the JSON, the header and the verify cmds in DIR instead of
their repo paths (used by the self-test). The probe grid is a 5 y grid over the square GUESS ± 60 at the room floor;
every probe paths from the patrol pause point, the reachability source. A grid point is floor when its probe is
REACHABLE, ends on the point and on the room floor, and is 4-connected to the source through floor points (BFS).
A spot off the grid counts as floor when its nearest grid point is; line of sight is sampled every 2 y on floor.

`pick` searches N in (8, 7, 6), then R in 28..36 nearest 35, then C within ±10 y of the guess (1 y steps, nearest
first), with the offsets below, and accepts the first set where all of these hold:
  cloud-cycle           (N - 1) * 15 s >= 75 s (the next point has been cloud-free that long)
  seat-ring-dist        every ranged/healer seat of point i is >= 20 y from RingPoint(i)
  seat-cloud-clearance  every seat (melee/ranged/healer, every count) and the slime spot of point i clears the
                        cloud dropped on point i-k (k = 1..N-1, age 15000k + 6000 ms) by CloudReach(age) + 3 y;
                        the FAIL value is the worst margin
  seat-fresh-cloud      ... and clears the cloud dropped on point i itself (k = 0, age 7000 ms: the step starts on
                        the cast and the boss rests on the point until it walks on) by CloudReach(7000) + 2 y; the
                        FAIL value is the worst margin
  healer-tank-dist      every healer seat of point i is <= 36 y from TankSpot(i) (the chord into point i extended
                        tankAhead past it, as Naxx40GrobbulusRules::TankSpot)
  spot-floor            every ring point, tank spot, slime spot and seat (melee <= 12, ranged <= 14, healer <= 12,
                        every count) is reachable floor; the FAIL value is how many are not
  spot-los              ... and in line of floor from C; the FAIL value is how many are not
  chord-los             consecutive ring points are joined by line of floor; the FAIL value is how many are not
  injection-spots       6-10 injection spots: reachable floor, >= 15 y apart, > 5 y of open floor around each,
                        within R + 6 of C, spread by farthest-point sampling; the FAIL value is how many were found
If no set passes it prints `FAIL <constraint> <best value>` for the furthest constraint any set reached, exits 1 and
writes NOTHING. It never relaxes a constraint. `verify` re-checks every constraint from the JSON (which carries the
floor map) plus the verify probes of the exact spots (ring, tank, slime and injection spots, every seat at the
largest counts, and the N wake spots), and prints OK.

Wake spots (ruling R22): the runtime appends one injection candidate per ring gap, at the mid-angle between points k
and k + 1, R + WAKE_OUT out (Naxx40GrobbulusRules::WakeSpots). They are not picked here, only verified: each must
probe REACHABLE from the source and sit on reachable floor with >= WAKE_CLEARANCE of open floor (`wake-floor`,
`wake-clearance`). At runtime an unreachable wake spot drops out through the path check.
"""
import json
import math
import os
import re
import sys
from collections import deque

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JSON_NAME = "naxx40-grobbulus-stations.json"
HEADER_NAME = "Naxx40GrobbulusStations.h"
JSON_OUT = os.path.join(ROOT, "tools", JSON_NAME)
HEADER_OUT = os.path.join(ROOT, "azerothcore-wotlk", "modules", "mod-playerbots", "src", "Ai", "Raid", "Naxx",
                          HEADER_NAME)
VERIFY_CMDS = "/tmp/nx40gb-verify.cmds"
VERIFY_CMDS_NAME = "nx40gb-verify.cmds"

MAP_ID = 533
GUESS = (3281.23, -3310.38)              # upstream's ring centre; the grid is centred on it
FLOOR_Z = 292.6                          # Grobbulus's room floor
SOURCE = (3255.30, -3310.34, FLOOR_Z)    # his patrol pause point: reachability is measured from here
SAME_FLOOR_DZ = 3.0
GRID_STEP = 5.0
GRID_HALF = 60.0
LOS_STEP = 2.0

START_ANGLE = 3.14159265                 # point 0 faces the pause point (west of C); not searched
N_ORDER = (8, 7, 6)
R_RANGE = range(28, 37)
C_SEARCH = 10                            # C within ± this of the guess, 1 y steps
# Keep in sync with Naxx40GrobbulusRules::SeatOffsets (same field order).
#  meleeIn 6.5 (ruling R16): melee reach against his CombatReach 6.75 is ~9.6 y; 6.5 keeps melee out of the spray's 2 y
#    boundary radius (Spell.cpp hits any unit that close regardless of the cone's arc) and out of the fresh cloud.
#  tankAhead 8.75 (ruling R14): 0.5 contact + 6.75 Grobbulus CombatReach + 1.5 player reach = the chase rest distance,
#    so a boss walking the chord into point i stops on the point.
OFFSETS = {"meleeIn": 6.5, "meleeFanDeg": 40.0, "rangedIn": 20.0, "healerIn": 23.0, "fanDeg": 35.0,
           "minGap": 3.0, "slimeIn": 9.0, "slimeBack": 6.0, "tankAhead": 8.75}
OFFSET_FIELDS = ["meleeIn", "meleeFanDeg", "rangedIn", "healerIn", "fanDeg", "minGap", "slimeIn", "slimeBack",
                 "tankAhead"]
MAX_COUNT = {"melee": 12, "ranged": 14, "healer": 12}

SEAT_RING_MIN = 20.0                     # ranged/healer seats from their own ring point
SEAT_RING_TOL = 0.01                     # a seat at exactly rangedIn = 20 y must pass (float rounding)
CLOUD_STEP_MS = 15000                    # one cloud per ring step
CLOUD_AGE_PAD_MS = 6000                  # the cloud on point i-1 is at least this old past one step
CLOUD_MARGIN = 3.0
FRESH_CLOUD_AGE_MS = 7000                # k = 0: the cloud dropped on the seat point itself
FRESH_CLOUD_MARGIN = 2.0
CLOUD_DAMAGE_MS = 61000                  # keep in sync with Naxx40GrobbulusRules::CloudReach
CLOUD_FREE_MIN_S = 75
HEAL_REACH = 36.0

INJ_MIN = 6
INJ_MAX = 10
INJ_SEP = 15.0
INJ_CLEARANCE = 5.0
INJ_BAND = 6.0
WAKE_OUT = 6.0                           # keep in sync with Naxx40GrobbulusRules::WAKE_OUT
WAKE_CLEARANCE = 3.0

DEG = math.pi / 180.0

PROBE_RE = re.compile(r"\.bgbots probe 533 (\S+) (\S+) (\S+) (\S+) (\S+) (\S+)")
VERDICT_RE = re.compile(
    r"probe: (?:(REACHABLE|BLOCKED) calc=\d type=0x[0-9a-f]+ points=(\d+) "
    r"end=\(([-\d.]+),([-\d.]+),([-\d.]+)\)|(NO GROUND|no loaded instance|no player))")


# ---------------------------------------------------------------- probe log

def parse(log_path):
    """Pair every sent probe with its verdict line, in order (same contract as naxx40-horsemen-stations.py)."""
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
        # Reachable grid points (x, y, z), the domain for injection spots.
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


# ---------------------------------------------------------------- geometry (ported from Naxx40GrobbulusRules.h)

def ring_angle(ring, i):
    return ring["startAngle"] - i * 2.0 * math.pi / ring["n"]


def ring_point(ring, i):
    a = ring_angle(ring, i)
    return (ring["c"][0] + ring["r"] * math.cos(a), ring["c"][1] + ring["r"] * math.sin(a))


def cw_tangent(ring, i):
    a = ring_angle(ring, i)
    return (math.sin(a), -math.cos(a))


def inward(ring, i):
    a = ring_angle(ring, i)
    return (-math.cos(a), -math.sin(a))


def tank_spot(ring, i, o):
    """On the chord from point i - 1 into point i, extended tankAhead past point i (ruling R14)."""
    p, q = ring_point(ring, i), ring_point(ring, (i + ring["n"] - 1) % ring["n"])
    d = math.dist(p, q)
    if d < 1e-4:
        return p
    return (p[0] + o["tankAhead"] * (p[0] - q[0]) / d, p[1] + o["tankAhead"] * (p[1] - q[1]) / d)


def rotate(v, rad):
    c, s = math.cos(rad), math.sin(rad)
    return (v[0] * c - v[1] * s, v[0] * s + v[1] * c)


def fan_angle(slot, count, fan_rad):
    if count <= 1:
        return 0.0
    slot = min(slot, count - 1)
    return -fan_rad + 2.0 * fan_rad * slot / (count - 1)


def seat_spot(ring, i, seat, slot, count, o):
    dist_in, fan_deg = o["rangedIn"], o["fanDeg"]
    if seat == "melee":
        dist_in, fan_deg = o["meleeIn"], o["meleeFanDeg"]
    elif seat == "healer":
        dist_in = o["healerIn"]
    fan_rad = fan_deg * DEG
    ang = fan_angle(slot, count, fan_rad)
    dist = dist_in
    if count > 1:
        step = 2.0 * fan_rad / (count - 1)
        chord = 2.0 * dist_in * math.sin(step * 0.5)
        if chord < o["minGap"] and slot % 2 == 1:
            dist = dist_in + o["minGap"]
    p = ring_point(ring, i)
    d = rotate(inward(ring, i), ang)
    return (p[0] + dist * d[0], p[1] + dist * d[1])


def slime_spot(ring, i, o):
    p, n, t = ring_point(ring, i), inward(ring, i), cw_tangent(ring, i)
    return (p[0] + o["slimeIn"] * n[0] - o["slimeBack"] * t[0], p[1] + o["slimeIn"] * n[1] - o["slimeBack"] * t[1])


def cloud_reach(age_ms):
    if age_ms > CLOUD_DAMAGE_MS:
        return 0.0
    return 2.0 + 0.00025 * age_ms


def seats(ring, i, o, kinds=("melee", "ranged", "healer"), counts=None):
    """(kind, slot, count, spot) for every seat of point i, every count 1..max (or only `counts[kind]`)."""
    out = []
    for kind in kinds:
        cs = [counts[kind]] if counts else range(1, MAX_COUNT[kind] + 1)
        for count in cs:
            for slot in range(count):
                out.append((kind, slot, count, seat_spot(ring, i, kind, slot, count, o)))
    return out


# ---------------------------------------------------------------- constraint model

STAGES = ["cloud-cycle", "seat-ring-dist", "seat-cloud-clearance", "seat-fresh-cloud", "healer-tank-dist",
          "spot-floor", "spot-los", "chord-los", "injection-spots"]
BETTER_HIGH = {"cloud-cycle", "seat-ring-dist", "seat-cloud-clearance", "seat-fresh-cloud", "injection-spots"}


def check_geometry(ring, o):
    """C-independent checks. Returns [(constraint, value)] for every one that fails."""
    fails = []
    n = ring["n"]
    cycle = (n - 1) * CLOUD_STEP_MS / 1000.0
    if not cycle >= CLOUD_FREE_MIN_S:
        fails.append(("cloud-cycle", cycle))
    ring_d, cloud_m, fresh_m, heal_d = math.inf, math.inf, math.inf, 0.0
    for i in range(n):
        rp = ring_point(ring, i)
        ts = tank_spot(ring, i, o)
        pts = seats(ring, i, o)
        for kind, _, _, s in pts:
            if kind != "melee":
                ring_d = min(ring_d, math.dist(s, rp))
            if kind == "healer":
                heal_d = max(heal_d, math.dist(s, ts))
        spots = [s for _, _, _, s in pts] + [slime_spot(ring, i, o)]
        fresh = cloud_reach(FRESH_CLOUD_AGE_MS) + FRESH_CLOUD_MARGIN
        for s in spots:
            fresh_m = min(fresh_m, math.dist(s, rp) - fresh)
        for k in range(1, n):
            reach = cloud_reach(CLOUD_STEP_MS * k + CLOUD_AGE_PAD_MS)
            if reach <= 0.0:
                continue
            cp = ring_point(ring, (i - k) % n)
            for s in spots:
                cloud_m = min(cloud_m, math.dist(s, cp) - (reach + CLOUD_MARGIN))
    if not ring_d >= SEAT_RING_MIN - SEAT_RING_TOL:
        fails.append(("seat-ring-dist", ring_d))
    if not cloud_m >= 0.0:
        fails.append(("seat-cloud-clearance", cloud_m))
    if not fresh_m >= 0.0:
        fails.append(("seat-fresh-cloud", fresh_m))
    if not heal_d <= HEAL_REACH:
        fails.append(("healer-tank-dist", heal_d))
    return fails


def spot_list(ring, o, counts=None):
    """(label, spot) for every spot the bots stand on, in a fixed order. counts=None: every count (the pick
    check); else only those counts (the verify probes)."""
    out = []
    for i in range(ring["n"]):
        out.append((f"p{i}.ring", ring_point(ring, i)))
        out.append((f"p{i}.tank", tank_spot(ring, i, o)))
        out.append((f"p{i}.slime", slime_spot(ring, i, o)))
        for kind, slot, count, s in seats(ring, i, o, counts=counts):
            out.append((f"p{i}.{kind}{slot}/{count}", s))
    return out


def relative_spots(ring, o):
    """Every spot_list spot as an offset from the ring centre (the same for every C at one R and N)."""
    c = ring["c"]
    return [(s[0] - c[0], s[1] - c[1]) for _, s in spot_list(ring, o)]


def check_floor(floor, ring, o, bound=None, rel=None):
    """C-dependent checks in stage order; stop at the first that fails. `bound` = {stage: best value so far}: a
    count that is already worse than the best stops early (it cannot become the best). `rel` = relative_spots()
    for this R and N, precomputed by the search. Returns (stage, value) or None when all hold."""
    bound = bound or {}
    c = ring["c"]
    if rel is None:
        rel = relative_spots(ring, o)
    spots = [(c[0] + dx, c[1] + dy) for dx, dy in rel]
    off = 0
    lim = bound.get("spot-floor", math.inf)
    if not floor.on_floor(c):
        off += 1
    for s in spots:
        if not floor.on_floor(s):
            off += 1
            if off > lim:
                break
    if off:
        return ("spot-floor", float(off))
    blind = 0
    lim = bound.get("spot-los", math.inf)
    for s in spots:
        if not floor.line_of_floor(c, s):
            blind += 1
            if blind > lim:
                break
    if blind:
        return ("spot-los", float(blind))
    n = ring["n"]
    cut = sum(not floor.line_of_floor(ring_point(ring, i), ring_point(ring, (i + 1) % n)) for i in range(n))
    if cut:
        return ("chord-los", float(cut))
    return None


def injection_candidates(floor, ring):
    return [p for p in floor.points
            if math.dist(p[:2], ring["c"]) <= ring["r"] + INJ_BAND and floor.clearance(p) > INJ_CLEARANCE]


def pick_injection(floor, ring):
    """Farthest-point sampling: seed with the candidate farthest from C, then add the candidate farthest from the
    chosen set while that distance is >= INJ_SEP, up to INJ_MAX. Ties go to the lower (x, y)."""
    cands = sorted(injection_candidates(floor, ring), key=lambda p: (p[0], p[1]))
    if not cands:
        return []
    first = max(cands, key=lambda p: (round(math.dist(p[:2], ring["c"]), 6), -p[0], -p[1]))
    chosen = [first]
    while len(chosen) < INJ_MAX:
        best, best_d = None, -1.0
        for p in cands:
            d = min(math.dist(p[:2], q[:2]) for q in chosen)
            if d > best_d + 1e-9:
                best, best_d = p, d
        if best is None or best_d < INJ_SEP:
            break
        chosen.append(best)
    return chosen


def check_injection(floor, ring, spots):
    """Every injection-spot rule, from the spots alone. Returns [(constraint, value)]."""
    fails = []
    if not INJ_MIN <= len(spots) <= INJ_MAX:
        fails.append(("injection-spots", float(len(spots))))
    for p in spots:
        if not floor.on_floor(p):
            fails.append(("injection-floor", 0.0))
        cl = floor.clearance(p)
        if not cl > INJ_CLEARANCE:
            fails.append(("injection-clearance", cl))
        d = math.dist(p[:2], ring["c"])
        if not d <= ring["r"] + INJ_BAND:
            fails.append(("injection-band", d))
    for a in range(len(spots)):
        for b in range(a + 1, len(spots)):
            d = math.dist(spots[a][:2], spots[b][:2])
            if not d >= INJ_SEP:
                fails.append(("injection-sep", d))
    return fails


# ---------------------------------------------------------------- search

def make_ring(c, r, n):
    return {"c": [round(c[0], 2), round(c[1], 2)], "r": float(r), "n": n, "startAngle": START_ANGLE}


def c_candidates():
    offs = [(dx, dy) for dx in range(-C_SEARCH, C_SEARCH + 1) for dy in range(-C_SEARCH, C_SEARCH + 1)]
    offs.sort(key=lambda d: (round(math.hypot(*d), 6), d))
    return [(GUESS[0] + dx, GUESS[1] + dy) for dx, dy in offs]


def search(floor):
    best = {}            # stage -> best value among sets that failed there
    deepest = -1

    def note(stage, value):
        nonlocal deepest
        cur = best.get(stage)
        if cur is None or (value > cur if stage in BETTER_HIGH else value < cur):
            best[stage] = value
        deepest = max(deepest, STAGES.index(stage))

    cs = c_candidates()
    for n in N_ORDER:
        for r in sorted(R_RANGE, key=lambda v: (abs(v - 35), v)):
            geo = check_geometry(make_ring(GUESS, r, n), OFFSETS)
            if geo:
                for stage, v in geo:
                    note(stage, v)
                continue
            rel = relative_spots(make_ring(GUESS, r, n), OFFSETS)
            for c in cs:
                ring = make_ring(c, r, n)
                f = check_floor(floor, ring, OFFSETS, best, rel)
                if f:
                    note(*f)
                    continue
                inj = pick_injection(floor, ring)
                if len(inj) < INJ_MIN:
                    note("injection-spots", float(len(inj)))
                    continue
                st = {"ring": ring, "offsets": dict(OFFSETS), "floorZ": FLOOR_Z, "source": list(SOURCE),
                      "injection": [[round(p[0], 2), round(p[1], 2), round(p[2], 2)] for p in inj],
                      "grid": floor.to_json()}
                bad = check_all(floor, st)       # backstop: the search and the checker must agree
                if bad:
                    for stage, v in bad:
                        if stage in STAGES:
                            note(stage, v)
                    continue
                return st, []
    stage = STAGES[deepest] if deepest >= 0 else "spot-floor"
    return None, [(stage, best.get(stage, 0.0))]


def check_all(floor, st):
    ring, o = st["ring"], st["offsets"]
    fails = check_geometry(ring, o)
    f = check_floor(floor, ring, o)
    if f:
        fails.append(f)
    fails += check_injection(floor, ring, st["injection"])
    return fails


# ---------------------------------------------------------------- output

def fnum(v):
    """Up to two decimals, at least one (8.75 -> 8.75, 6.5 -> 6.5, 40 -> 40.0): offsets must round-trip."""
    t = f"{v:.2f}".rstrip("0")
    return t + "0" if t.endswith(".") else t


def render_header(st, provisional=False, note=None):
    ring, o = st["ring"], st["offsets"]
    inj = st["injection"]
    lines = ["// GENERATED by tools/naxx40-grobbulus-stations.py — do not hand-edit (spec 2026-11-02 §5)."]
    if note:
        lines.append(note)
    lines += [
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "#include \"Naxx40GrobbulusRules.h\"",
        "",
        "namespace Naxx40GrobbulusStations",
        "{",
        f"    constexpr bool PROVISIONAL = {'true' if provisional else 'false'};",
        "    // Kite ring: centre, radius, point count, angle of point 0 (points run clockwise, decreasing angle).",
        f"    constexpr Naxx40GrobbulusRules::Ring RING = {{ {{{ring['c'][0]:.2f}f, {ring['c'][1]:.2f}f}}, "
        f"{ring['r']:.1f}f, {ring['n']}, {ring['startAngle']:.8f}f }};",
        "    // meleeIn, meleeFanDeg, rangedIn, healerIn, fanDeg, minGap, slimeIn, slimeBack, tankAhead",
        "    constexpr Naxx40GrobbulusRules::SeatOffsets OFFSETS = { "
        + ", ".join(f"{fnum(o[k])}f" for k in OFFSET_FIELDS) + " };",
        f"    constexpr float FLOOR_Z = {st['floorZ']:.1f}f;",
        "    // Mutagen Injection spots; iterate to INJECTION_SPOT_COUNT (a PROVISIONAL header holds one {0, 0} "
        "sentinel).",
        "    constexpr Naxx40GrobbulusRules::Vec2 INJECTION_SPOTS[] = {",
    ]
    body = inj if inj else [[0.0, 0.0]]
    lines += [f"        {{{p[0]:.2f}f, {p[1]:.2f}f}}{',' if k < len(body) - 1 else ''}" for k, p in enumerate(body)]
    lines += [
        "    };",
        f"    constexpr uint32_t INJECTION_SPOT_COUNT = {len(inj)};",
        "}",
        "",
    ]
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


def wake_spot(ring, k):
    """Ruling R22: mid-angle between ring points k and k + 1, R + WAKE_OUT out (Naxx40GrobbulusRules::WakeSpots)."""
    a = ring_angle(ring, k) - math.pi / ring["n"]
    r = ring["r"] + WAKE_OUT
    return (ring["c"][0] + r * math.cos(a), ring["c"][1] + r * math.sin(a))


def check_wake(floor, ring):
    """The wake spots on the JSON floor map: reachable floor with WAKE_CLEARANCE of open floor."""
    fails = []
    for k in range(ring["n"]):
        p = wake_spot(ring, k)
        if not floor.on_floor(p):
            fails.append((f"wake-floor wake{k}", 0.0))
        cl = floor.clearance(p)
        if not cl >= WAKE_CLEARANCE:
            fails.append((f"wake-clearance wake{k}", cl))
    return fails


def verify_spots(st):
    ring, o = st["ring"], st["offsets"]
    spots = spot_list(ring, o, counts=MAX_COUNT)
    spots += [(f"inj{k}", tuple(p)) for k, p in enumerate(st["injection"])]
    spots += [(f"wake{k}", wake_spot(ring, k)) for k in range(ring["n"])]
    return spots


def write_verify_cmds(path, floor, st):
    with open(path, "w") as f:
        f.write("\n".join(probe_line((p[0], p[1], floor.z_at(p))) for _, p in verify_spots(st)) + "\n")


def cmd_pick(log_path, out_dir):
    results = parse(log_path)
    parsed = {Floor.cell(r["to"]) for r in results}
    expected = set(grid_cells())
    if not expected <= parsed:
        print(f"FAIL probe-log-incomplete {len(parsed & expected)}/{len(expected)}")
        sys.exit(1)
    floor = Floor.from_results(results)
    if not floor.reach:
        # No floor grid point within GRID_STEP of the pause point (is the character parked in Grobbulus's room?).
        print("FAIL source-floor 0.00")
        sys.exit(1)
    st, fails = search(floor)
    if st is None:
        report_fails(fails)

    json_out, header_out, verify_cmds = out_paths(out_dir)
    header = render_header(st)
    with open(json_out, "w") as f:
        json.dump(st, f, indent=2)
    with open(header_out, "w") as f:
        f.write(header)
    write_verify_cmds(verify_cmds, floor, st)

    ring = st["ring"]
    print(f"ring C=({ring['c'][0]:.2f}, {ring['c'][1]:.2f}) R={ring['r']:.0f} N={ring['n']}  "
          f"injection spots {len(st['injection'])}")
    print(f"wrote {json_out}, {header_out} and {verify_cmds} ({len(verify_spots(st))} probes)\n")
    print(header)


def cmd_verify(log_path, out_dir):
    json_out, _, _ = out_paths(out_dir)
    if not os.path.exists(json_out):
        sys.exit(f"verify: {json_out} missing — run pick first")
    st = json.load(open(json_out))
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
    fails = check_all(floor, st) + check_wake(floor, st["ring"])
    for c, d in fails:
        print(f"FAIL {c} {d:.2f}")
    if not fails:
        print("constraints: all hold")
    if bad or fails:
        sys.exit(1)
    print("OK")


def cmd_verify_cmds(out_dir):
    """Rewrite the verify commands from the JSON alone (no probe log), e.g. after the wake spots were added."""
    json_out, _, verify_cmds = out_paths(out_dir)
    if not os.path.exists(json_out):
        sys.exit(f"verify-cmds: {json_out} missing — run pick first")
    st = json.load(open(json_out))
    floor = Floor.from_json(st["grid"])
    write_verify_cmds(verify_cmds, floor, st)
    print(f"wrote {verify_cmds} ({len(verify_spots(st))} probes)")
    for c, d in check_wake(floor, st["ring"]):
        print(f"FAIL {c} {d:.2f}")


def cmd_selftest_log(radius, log_path, cmds_path):
    """Hidden: answer every probe command (the gen grid, or the lines of `cmds_path`) as a flat open disc of
    `radius` around the guess would, in wgconsole.py's log format. The source is taken to be on the room floor, so
    every in-disc target is REACHABLE (the BFS still has to find floor within GRID_STEP of the source)."""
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
    elif len(argv) == 3 and argv[1] == "pick":
        cmd_pick(argv[2], out_dir)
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
