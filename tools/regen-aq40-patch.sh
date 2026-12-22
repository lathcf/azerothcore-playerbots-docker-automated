#!/usr/bin/env bash
# regen-aq40-patch.sh — re-cut patches/0016-playerbot-aq40.patch from the fork working tree at
# azerothcore-wotlk/modules/mod-playerbots.
#
# HYBRID with upstream's own AQ40 strategy (mod-playerbots 889e9dd, #3055; 2026-12 bump). Upstream's "aq40"
# strategy runs Skeram, Bug Trio, Sartura, Fankriss, Viscidus and Ouro; ours keeps Twin Emperors v2, Princess
# Huhuran and C'Thun. 0016 is:
#   * NEW files in src/Ai/Raid/Aq40/: Aq40Overlay*.{h,cpp} (prefixed: the module's CMake puts every source dir on
#     the include path, so a basename shared with upstream's Aq40*.h would be ambiguous) plus Aq40TwinsRules.h and
#     Aq40HuhuranRules.h (no upstream twin; the standalone tests include them by that path).
#   * upstream src/Ai/Raid/Aq40/Aq40Strategy.cpp: appends our triggers/multipliers, and AppendTargetExclusions
#     stands aside inside our encounters.
#   * upstream src/Ai/Raid/Aq40/Aq40Multipliers.h: Aq40EncounterMultiplier stands aside inside our encounters.
#   * src/Bot/Engine/BuildShared{Action,Trigger}Contexts.cpp: registers our two contexts (no other patch).
#   * src/Bot/PlayerbotAI.cpp: the include + HasAuraToDispel's Wyvern Sting skip. BASELINE-AWARE: overlay 0003 and
#     0004 are EARLIER on that file (rebuilt into the index), overlay 0022 and mod-era-talents 02-era-ai.patch are
#     LATER (stripped from the working copy by reverse-apply). 0014 (Sunwell) was retired 2026-12 and is in no
#     baseline any more; 0016's old ApplyInstanceStrategies "aq40"/case 531 hunks are upstream's own now.
#
# LITERAL PATHS ONLY on every git/cp line — neither zsh nor fish word-splits an unquoted var,
# so a `for f in $FILES` loop silently copies nothing and cuts an empty patch.
#
# Re-runnable; leaves the fork tree and index exactly as found.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
AC="$ROOT/azerothcore-wotlk"
PB="$AC/modules/mod-playerbots"
OUT="$ROOT/patches/0016-playerbot-aq40.patch"
P0003="$ROOT/patches/0003-playerbot-wintergrasp.patch"
P0004="$ROOT/patches/0004-playerbot-wintergrasp-siege.patch"
P0022="$ROOT/patches/0022-playerbot-naxx40.patch"
ERA_AI="$AC/modules/mod-era-talents/patches/playerbots/02-era-ai.patch"

[[ -d "$PB/.git" ]] || { echo "ERROR: $PB is not a git clone (run setup.sh first)" >&2; exit 1; }
for p in "$P0003" "$P0004"; do
  [[ -f "$p" ]] || { echo "ERROR: baseline patch $(basename "$p") missing" >&2; exit 1; }
done

[[ -f "$PB/src/Ai/Raid/Aq40/Aq40Overlay.cpp" ]] \
  || { echo "ERROR: src/Ai/Raid/Aq40/Aq40Overlay.cpp missing — AQ40 overlay edits not in the fork worktree" >&2; exit 1; }
grep -q 'Aq40Overlay::InitTriggers' "$PB/src/Ai/Raid/Aq40/Aq40Strategy.cpp" \
  || { echo "ERROR: upstream Aq40Strategy.cpp does not call Aq40Overlay::InitTriggers — our triggers never run" >&2; exit 1; }
grep -q 'Aq40Overlay::InitMultipliers' "$PB/src/Ai/Raid/Aq40/Aq40Strategy.cpp" \
  || { echo "ERROR: upstream Aq40Strategy.cpp does not call Aq40Overlay::InitMultipliers" >&2; exit 1; }
grep -q 'Aq40Overlay::OwnsEncounter' "$PB/src/Ai/Raid/Aq40/Aq40Multipliers.h" \
  || { echo "ERROR: upstream Aq40EncounterMultiplier does not stand aside — its vetoes would hit our actions" >&2; exit 1; }
grep -q 'RaidAq40OverlayTriggerContext' "$PB/src/Bot/Engine/BuildSharedTriggerContexts.cpp" \
  || { echo "ERROR: trigger context not wired — that failure is SILENT at runtime" >&2; exit 1; }
grep -q 'RaidAq40OverlayActionContext' "$PB/src/Bot/Engine/BuildSharedActionContexts.cpp" \
  || { echo "ERROR: action context not wired — that failure is SILENT at runtime" >&2; exit 1; }
grep -q 'HuhuranKeepWyvernSting' "$PB/src/Bot/PlayerbotAI.cpp" \
  || { echo "ERROR: PlayerbotAI.cpp has no Wyvern Sting dispel skip" >&2; exit 1; }
# Every untracked file under Aq40/ rides along via `add -N`, so make sure they are all ours.
STRAY="$(git -C "$PB" ls-files --others --exclude-standard -- src/Ai/Raid/Aq40 \
  | grep -vE '^src/Ai/Raid/Aq40/(Aq40Overlay[A-Za-z_]*\.(h|cpp)|Aq40TwinsRules\.h|Aq40HuhuranRules\.h)$' || true)"
[[ -z "$STRAY" ]] || { echo "ERROR: unexpected untracked files under src/Ai/Raid/Aq40:" >&2; echo "$STRAY" >&2; exit 1; }

TMP="$(mktemp -d)"
restore() {
  [[ -f "$TMP/PlayerbotAI.cpp" ]] && cp "$TMP/PlayerbotAI.cpp" "$PB/src/Bot/PlayerbotAI.cpp"
  git -C "$PB" reset -q -- src/Bot/PlayerbotAI.cpp src/Ai/Raid/Aq40 2>/dev/null || true
  rm -rf "$TMP"
}
trap restore EXIT

# PlayerbotAI.cpp: index baseline = pristine + the EARLIER patches on it (0003, 0004).
cp "$PB/src/Bot/PlayerbotAI.cpp" "$TMP/PlayerbotAI.cpp"
git -C "$PB" checkout -- src/Bot/PlayerbotAI.cpp
git -C "$AC" apply --include=modules/mod-playerbots/src/Bot/PlayerbotAI.cpp "$P0003"
git -C "$AC" apply --include=modules/mod-playerbots/src/Bot/PlayerbotAI.cpp "$P0004"
git -C "$PB" add -- src/Bot/PlayerbotAI.cpp
cp "$TMP/PlayerbotAI.cpp" "$PB/src/Bot/PlayerbotAI.cpp"
# LATER patches on PlayerbotAI.cpp, stripped from the working copy in reverse order of application: mod-era-talents'
# 02-era-ai.patch (applied by its apply-patches.sh after the overlay loop; it leaked into the 2026-09-25 C'Thun
# re-cut), then overlay 0022 (Naxx40 pre-cast hooks, the 28169 dispel skip, Gluth's tranq interrupt). The EXIT trap
# restores the real file from $TMP.
if [[ -f "$ERA_AI" ]]; then
  if git -C "$AC" apply -R --check --include=modules/mod-playerbots/src/Bot/PlayerbotAI.cpp "$ERA_AI" 2>/dev/null; then
    git -C "$AC" apply -R --include=modules/mod-playerbots/src/Bot/PlayerbotAI.cpp "$ERA_AI"
  else
    echo "WARN: era 02-era-ai.patch does not reverse-apply on PlayerbotAI.cpp — contamination canary decides" >&2
  fi
fi
if [[ -f "$P0022" ]]; then
  if git -C "$AC" apply -R --check --include=modules/mod-playerbots/src/Bot/PlayerbotAI.cpp "$P0022" 2>/dev/null; then
    git -C "$AC" apply -R --include=modules/mod-playerbots/src/Bot/PlayerbotAI.cpp "$P0022"
  else
    echo "WARN: 0022 does not reverse-apply on PlayerbotAI.cpp — contamination canary decides" >&2
  fi
fi
git -C "$PB" add -N -- src/Ai/Raid/Aq40

git -C "$PB" diff --src-prefix=a/modules/mod-playerbots/ --dst-prefix=b/modules/mod-playerbots/ -- \
  src/Ai/Raid/Aq40 \
  src/Bot/PlayerbotAI.cpp \
  src/Bot/Engine/BuildSharedTriggerContexts.cpp \
  src/Bot/Engine/BuildSharedActionContexts.cpp > "$OUT"
# Put the real PlayerbotAI.cpp (0022 + era hunks included) and the index back NOW, so the reverse-apply gate below
# checks the patch against the worktree exactly as it is built.
restore
trap - EXIT

fail() { echo "GATE FAIL: $*" >&2; rm -f "$OUT"; exit 1; }
[[ -s "$OUT" ]] || fail "generated patch is empty"

# Only these UPSTREAM (tracked) files may be modified; everything else in the patch must be a new file of ours.
MODIFIED="$(awk '/^diff --git/ { f = $3 } /^index / && f { print f; f = "" } /^new file/ { f = "" }' "$OUT" \
  | sed 's#^a/modules/mod-playerbots/##' | sort)"
EXPECTED="$(printf '%s\n' src/Ai/Raid/Aq40/Aq40Multipliers.h src/Ai/Raid/Aq40/Aq40Strategy.cpp \
  src/Bot/Engine/BuildSharedActionContexts.cpp src/Bot/Engine/BuildSharedTriggerContexts.cpp src/Bot/PlayerbotAI.cpp \
  | sort)"
[[ "$MODIFIED" == "$EXPECTED" ]] || fail "modified upstream files differ from the expected five:
$MODIFIED"

# CONTAMINATION CANARY. Cross-patch leaks (a baseline miss embedding another patch's hunk) can only land in the
# SHARED file PlayerbotAI.cpp. Scoped to ADDED/REMOVED lines only — grepping context lines makes a gate that can never
# fail, which has happened three times in this project.
PBAI_HUNKS="$(awk '/^diff --git/ { keep = ($0 ~ /src\/Bot\/PlayerbotAI\.cpp/) } keep' "$OUT")"
PBAI_CHANGED="$(printf '%s\n' "$PBAI_HUNKS" | grep -E '^[+-]' | grep -v '^[+-][+-][+-]' || true)"
for token in 'HuhuranKeepWyvernSting' '#include "Aq40OverlayHelpers.h"'; do
  printf '%s\n' "$PBAI_CHANGED" | grep -qF -- "$token" || fail "PlayerbotAI.cpp hunk missing '$token'"
done
for banned in "SWP" "sunwell" "case 580" "case 531" "SMSG_BATTLEFIELD_MGR_ENTRY_INVITE" "isBFGroup" "IsWarTime" \
              "PerfMonitorOperation" "EraTalentBots" "KeepPrecastHeal" "CancelPrecastHeal" "InterruptForTranq" \
              "Naxx40" "28169"; do
  if printf '%s\n' "$PBAI_CHANGED" | grep -qF -- "$banned"; then
    fail "0016 PlayerbotAI.cpp hunk contains '$banned' — another patch's hunks leaked in."
  fi
done
# The worktree must contain exactly this patch: reverse-applying it must be clean. PlayerbotAI.cpp is excluded: 0022's
# include lines sit right under ours, so 0016's context there only matches before 0022 is applied (the full ordered
# apply on a pristine fork is what proves that hunk).
git -C "$AC" apply --reverse --check --exclude=modules/mod-playerbots/src/Bot/PlayerbotAI.cpp "$OUT" \
  || fail "patch does not reverse-apply against the fork worktree"

echo "==> cut $(basename "$OUT") ($(wc -l < "$OUT") lines)"
git -C "$AC" apply --stat "$OUT" | tail -1 | sed 's/^/    /'
