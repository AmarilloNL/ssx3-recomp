#!/bin/sh
# Regenerate src/recomp/gen from game-dump/xbox-eu/default.xbe.
#   scripts/regen.sh          lift again (after changing recomp_manual.c)
#   scripts/regen.sh --full   also re-run analysis (after changing config/seed_functions.json)
# Only files whose contents changed are copied, so the next build is incremental.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
XBE="$ROOT/game-dump/xbox-eu/default.xbe"
TMP="$ROOT/build/gen-tmp"
cd "$ROOT/tools/xboxrecomp"

if [ "$1" = "--full" ]; then
    py -3 -m tools.xbe_parser "$XBE" --json "$ROOT/game-dump/xbox-eu/default_analysis.json" > /dev/null
    py -3 -m tools.disasm "$XBE" --force --seed-functions "$ROOT/config/seed_functions.json" | tail -3
    py -3 -m tools.func_id "$XBE" | tail -1
    py -3 -m tools.abi_analysis "$XBE" | tail -1
fi

rm -rf "$TMP"
py -3 -m tools.recomp "$XBE" --all --split 250 --back-edge-yield \
    --game-name "SSX 3" --gen-dir "$TMP" \
    --exclude-manual "$ROOT/src/recomp_manual.c" 2>&1 | grep -v "gen-tmp.recomp_" || true
mkdir -p "$ROOT/src/recomp/gen"
for f in "$TMP"/*; do
    d="$ROOT/src/recomp/gen/$(basename "$f")"
    cmp -s "$f" "$d" || { cp "$f" "$d"; echo "changed: $(basename "$f")"; }
done
for d in "$ROOT"/src/recomp/gen/*; do
    [ -e "$TMP/$(basename "$d")" ] || { rm "$d"; echo "removed: $(basename "$d")"; }
done
