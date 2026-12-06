#!/usr/bin/env bash
# SSX 3 PC port - installer for Linux (and Steam Deck).
#
# Downloads this project's latest source (no game code or data) and builds the game from YOUR OWN
# original Xbox SSX 3 disc image with scripts/build-ssx3-linux.sh, as ssx3-recomp.exe does on Windows.
# Run it again to update: only what changed is rebuilt, and your saves (~/.local/share/ssx3) and
# settings (ssx3.toml next to the game) are kept.
#
# Usage: bash ssx3-linux-installer.sh [--folder DIR] [--iso PATH] [--no-menu] [--portable]
#   --folder: where the port goes (default ~/SSX3-PC; the game ends up in DIR/source/dist/SSX3).
#   The other options go to the build script (see the top of scripts/build-ssx3-linux.sh): without
#   --iso it asks for your disc image with a file dialog.
set -euo pipefail

source_url=https://github.com/AmarilloNL/ssx3-recomp/archive/refs/heads/main.tar.gz
folder="$HOME/SSX3-PC"
args=()
while [ $# -gt 0 ]; do
  case "$1" in
    --folder) folder=${2:?--folder needs a directory}; shift 2 ;;
    --source-url) source_url=${2:?}; shift 2 ;; # (testing: another archive of the source)
    *) args+=("$1"); shift ;;
  esac
done
for tool in curl tar; do
  command -v "$tool" >/dev/null || { echo "Please install $tool first, then run this again."; exit 1; }
done

source="$folder/source"
mkdir -p "$source"
echo "==> Downloading the SSX 3 PC port source (no game files) into $source"
archive=$(mktemp)
new=$(mktemp -d)
trap 'rm -rf "$archive" "$new"' EXIT
curl -fsSL -o "$archive" "$source_url" || { echo "Downloading the source failed."; exit 40; }
tar -xzf "$archive" --strip-components=1 -C "$new" || { echo "Unpacking the source failed."; exit 40; }
# Files removed or renamed upstream don't linger in the source folders. Build output (tools, the
# build folders, dist, the generated code) stays.
for dir in patches scripts src config installer third_party art; do
  [ -d "$source/$dir" ] || continue
  (cd "$source/$dir" && find . -type f -not -path './recomp/gen/*') | while IFS= read -r f; do
    [ -e "$new/$dir/$f" ] || rm -f "$source/$dir/$f"
  done
done
# Only changed files are copied, and they get the current time rather than the commit's: the build
# recompiles files newer than its last build, and the commit can be older than that build.
(cd "$new" && find . -type f) | while IFS= read -r f; do
  cmp -s "$new/$f" "$source/$f" && continue
  mkdir -p "$(dirname "$source/$f")"
  cp "$new/$f" "$source/$f" || { echo "Copying the source failed."; exit 1; }
done || exit 1
exec bash "$source/scripts/build-ssx3-linux.sh" "${args[@]}"
