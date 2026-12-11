#!/usr/bin/env bash
# Packs a game built by scripts/build-ssx3-linux.sh in its Ubuntu 24.04 container (dist/SSX3, with
# libSDL3.so.0 next to it) into one file, SSX3.AppImage. The offline builder AppImage runs this after the
# build; it works on its own too. Needs mksquashfs and ldd.
#
# Usage: make-game.sh <dist folder> <AppImage runtime file> <output file>
#        make-game.sh --folder <dist folder> <game folder>
# It is put together next to the dist folder (the build folder, which has the room: the game's files are
# linked, not copied) and written as <output>.part first: an existing file is replaced only by a complete
# one, and a run stopped half-way leaves nothing hidden in the output folder.
# --folder (the builder's --prepare, for RecompLauncher): the same files in a plain folder instead, which
# the game runs from; what the game keeps there (userdata, ssx3.toml, logs, caches) stays.
set -euo pipefail
usage="Usage: $0 <dist folder> <AppImage runtime> <output file>, or $0 --folder <dist folder> <game folder>"

# The libraries the game needs, next to it (it finds them there: RUNPATH $ORIGIN), except the system's
# own: the C library, the C++ runtime (the graphics driver loads the system's, newer than any bundled
# one), graphics, windowing, sound and devices.
bundle_libs() {   # bundle_libs <folder with ssx3>
  local skip='^(ld-linux|libc|libm|libdl|libpthread|librt|libresolv|libutil|libstdc\+\+|libgcc_s|libz|libvulkan|libGL|libEGL|libGLX|libGLdispatch|libOpenGL|libX|libxcb|libwayland|libxkbcommon|libdecor|libasound|libpulse|libpipewire|libjack|libudev|libdbus|libsystemd|libdrm|libgbm)[.-]'
  ldd "$1/ssx3" | awk '$2 == "=>" && $3 ~ /^\// {print $1, $3}' | while read -r name path; do
    [[ $name =~ $skip ]] && continue
    [ -e "$1/$name" ] || cp -L "$path" "$1/$name"
  done
}

if [ "${1:-}" = --folder ]; then
  [ $# = 3 ] || { echo "$usage" >&2; exit 2; }
  dist=$(realpath "$2") dest=$(realpath -m "$3")
  [ -x "$dist/ssx3" ] && [ -f "$dist/game/default.xbe" ] || { echo "No built game in $dist" >&2; exit 2; }
  mkdir -p "$dest"
  # (each file replaced, not overwritten: a copy of the game that still runs keeps its own)
  for f in "$dist/ssx3" "$dist"/lib*.so* "$dist/LICENSE" "$dist/NOTICE" "$dist/ssx3.png"; do
    [ -e "$f" ] || continue
    cp -L "$f" "$dest/.new" && mv -f "$dest/.new" "$dest/${f##*/}"
  done
  rm -rf "$dest/game.new"
  cp -al "$dist/game" "$dest/game.new" 2>/dev/null || { rm -rf "$dest/game.new"; cp -r "$dist/game" "$dest/game.new"; }
  rm -rf "$dest/game"
  mv "$dest/game.new" "$dest/game"
  [ -d "$dist/licenses" ] && mkdir -p "$dest/licenses" && cp -rf "$dist/licenses/." "$dest/licenses/"
  bundle_libs "$dest"
  echo "Put the game together in $dest"
  exit 0
fi

[ $# = 3 ] || { echo "$usage" >&2; exit 2; }
dist=$(realpath "$1") runtime=$(realpath "$2") out=$(realpath -m "$3")
here=$(cd "$(dirname "$0")" && pwd)
[ -x "$dist/ssx3" ] && [ -f "$dist/game/default.xbe" ] || { echo "No built game in $dist" >&2; exit 2; }
[ -s "$runtime" ] || { echo "No AppImage runtime: $runtime" >&2; exit 2; }

tmp=$(mktemp -d "$(dirname "$dist")/.SSX3.AppImage.XXXXXX")
trap 'rm -rf "$tmp" "$out.part"' EXIT
app=$tmp/AppDir
mkdir "$app"
cp "$here/game-AppRun" "$app/AppRun"
chmod +x "$app/AppRun"
cp "$dist/ssx3" "$app/"
cp -al "$dist/game" "$app/game" 2>/dev/null || cp -r "$dist/game" "$app/game"
for f in "$dist"/lib*.so* "$dist/LICENSE" "$dist/NOTICE" "$dist/ssx3.png"; do [ -e "$f" ] && cp -L "$f" "$app/"; done
[ -d "$dist/licenses" ] && cp -r "$dist/licenses" "$app/"
ln -s ssx3.png "$app/.DirIcon"
printf '%s\n' '[Desktop Entry]' 'Type=Application' 'Name=SSX 3' 'Comment=SSX 3 PC port' 'Exec=ssx3' 'Icon=ssx3' \
  'Categories=Game;' 'Terminal=false' > "$app/ssx3.desktop"

bundle_libs "$app"

mksquashfs "$app" "$tmp/image" -comp zstd -root-owned -noappend -quiet
cat "$runtime" "$tmp/image" > "$out.part"
chmod +x "$out.part"
mv -f "$out.part" "$out"
echo "Made $out ($(du -h "$out" | cut -f1))"
