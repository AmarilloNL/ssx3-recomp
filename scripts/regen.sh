#!/bin/sh
# Re-run the recompiler and copy only changed files into src/recomp/gen,
# so an incremental build recompiles just what changed.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TMP="$ROOT/build/gen-tmp"
rm -rf "$TMP"
cd "$ROOT/tools/xboxrecomp"
py -3 -m tools.recomp "$ROOT/game-dump/xbox-eu/default.xbe" --all --split 250 \
    --game-name "SSX 3" --gen-dir "$TMP" \
    --exclude-manual "$ROOT/src/recomp_manual.c" | grep -v 'recomp_0'
mkdir -p "$ROOT/src/recomp/gen"
for f in "$TMP"/*; do
    d="$ROOT/src/recomp/gen/$(basename "$f")"
    cmp -s "$f" "$d" || { cp "$f" "$d"; echo "changed: $(basename "$f")"; }
done
for d in "$ROOT"/src/recomp/gen/*; do
    [ -e "$TMP/$(basename "$d")" ] || { rm "$d"; echo "removed: $(basename "$d")"; }
done
