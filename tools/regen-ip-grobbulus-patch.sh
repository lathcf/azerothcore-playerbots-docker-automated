#!/usr/bin/env bash
# regen-ip-grobbulus-patch.sh — re-cut patches/0025-ip-naxx40-grobbulus-cloud-filter.patch from the fork
# working tree at azerothcore-wotlk/modules/mod-individual-progression.
#
# 0025: IP's naxx40_spells.sql rebinds Grobbulus Poison Cloud's damage tick (28241) to
# spell_grobbulus_poison_cloud_poison_damage_40, which only lowers the damage. That replaced the core's
# spell_grobbulus_poison binding, which filters targets to those inside the cloud's own growing combat reach,
# so every cloud hit every player within the spell's 30 y radius. 0025 adds that filter (unconditionally, all
# difficulties) to IP's script.
#
# NOT baseline-aware: 0025 touches ONLY src/naxx40Scripts/custom_spells_40.cpp, and no other overlay or
# mod-era-talents patch touches it (checked 2026-11-02). A plain scoped diff therefore emits exactly 0025's
# hunks. The prefix flags make the patch apply from the fork root, matching how setup.sh's apply_patches runs
# `git -C "$AC_DIR" apply`.
#
# LITERAL PATHS ONLY on every git line. zsh does not word-split an unquoted $var, so a
# `for f in $FILES` loop would cut an empty patch (this trap has bitten the WG/publish recipes).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
AC="$ROOT/azerothcore-wotlk"
IP="$AC/modules/mod-individual-progression"
OUT="$ROOT/patches/0025-ip-naxx40-grobbulus-cloud-filter.patch"

[[ -d "$IP/.git" ]] || { echo "ERROR: $IP is not a git clone (run setup.sh first)" >&2; exit 1; }
git -C "$IP" diff \
  --src-prefix=a/modules/mod-individual-progression/ \
  --dst-prefix=b/modules/mod-individual-progression/ \
  -- src/naxx40Scripts/custom_spells_40.cpp \
  > "$OUT"

# Gates. A bad patch here plus a module reset would orphan the work.
[[ -s "$OUT" ]] || { echo "GATE FAIL: generated patch is empty" >&2; exit 1; }
if grep '^diff --git' "$OUT" \
    | grep -v ' a/modules/mod-individual-progression/src/naxx40Scripts/custom_spells_40.cpp '; then
  echo "GATE FAIL: patch touches unexpected files (listed above)" >&2; exit 1
fi
grep -q '^+.*SpellObjectAreaTargetSelectFn(spell_grobbulus_poison_cloud_poison_damage_40::FilterTargets' "$OUT" \
  || { echo "GATE FAIL: patch does not register the Poison Cloud target filter" >&2; exit 1; }
# The worktree must contain exactly this patch: reverse-applying it must be clean.
git -C "$AC" apply --reverse --check "$OUT" \
  || { echo "GATE FAIL: patch does not reverse-apply against the fork worktree" >&2; exit 1; }

echo "OK: wrote $OUT ($(wc -l < "$OUT") lines)"
git -C "$AC" apply --stat "$OUT" | sed 's/^/    /'
