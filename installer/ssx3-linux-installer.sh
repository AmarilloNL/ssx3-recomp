#!/usr/bin/env bash
# SSX 3 PC port - installer for Linux (and Steam Deck).
#
# Downloads this project's latest source (no game code or data) and builds the game from YOUR OWN
# original Xbox SSX 3 disc image with scripts/build-ssx3-linux.sh, as ssx3-recomp.exe does on Windows.
# Run it again to update: only what changed is rebuilt, and your saves (~/.local/share/ssx3) and
# settings (ssx3.toml next to the game) are kept.
#
# Usage: bash ssx3-linux-installer.sh [--folder DIR] [--iso PATH] [--no-menu] [--portable]
#   --folder: where the port goes (the game ends up in DIR/source/dist/SSX3). Without it a folder
#   dialog asks (on a desktop; for an SD card on a Steam Deck, say), starting at the last folder
#   chosen or ~/SSX3-PC; without a dialog it is that folder.
#   The other options go to the build script (see the top of scripts/build-ssx3-linux.sh): without
#   --iso it asks for your disc image with a file dialog.
set -euo pipefail

# A window of its own when started without one (double-clicked in the file manager): the build takes a
# while and its progress and errors are shown there. (SSX3_INSTALLER_WINDOW=no: never.)
if [ ! -t 1 ] && [ -z "${SSX3_INSTALLER_WINDOW:-}" ] && [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
  export SSX3_INSTALLER_WINDOW=1
  run=(bash -c 'bash "$0" "$@"; echo; read -r -p "Press Enter to close this window. " _' "$(realpath "$0")" "$@")
  for t in konsole gnome-terminal ptyxis kgx xfce4-terminal x-terminal-emulator xterm; do
    command -v "$t" >/dev/null || continue
    case $t in
      gnome-terminal|ptyxis|kgx) exec "$t" -- "${run[@]}" ;;
      xfce4-terminal) exec "$t" -x "${run[@]}" ;;
      *) exec "$t" -e "${run[@]}" ;;
    esac
  done
  unset SSX3_INSTALLER_WINDOW
fi

source_url=https://github.com/AmarilloNL/ssx3-recomp/archive/refs/heads/main.tar.gz
remembered="${XDG_CONFIG_HOME:-$HOME/.config}/ssx3-recomp/folder"   # the last folder chosen, for updates
folder=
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

if [ -z "$folder" ]; then
  last=$(cat "$remembered" 2>/dev/null || true)
  [ -n "$last" ] && [ -d "$last" ] || last="$HOME/SSX3-PC"
  folder=$last
  if [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
    # the folder SSX 3 goes in; picking a drive or any other folder puts it in an SSX3-PC folder there
    start=$last; [ -d "$start" ] || start=$HOME
    title='Choose where SSX 3 goes (about 10 GB): it goes in an SSX3-PC folder there'
    picked=
    if command -v kdialog >/dev/null; then
      picked=$(kdialog --title "$title" --getexistingdirectory "$start" 2>/dev/null) || { echo "No folder chosen."; exit 1; }
    elif command -v zenity >/dev/null; then
      picked=$(zenity --file-selection --directory --title="$title" --filename="$start/" 2>/dev/null) || { echo "No folder chosen."; exit 1; }
    fi
    if [ -n "$picked" ]; then
      if [ "$(basename "$picked")" = SSX3-PC ] || [ -f "$picked/source/scripts/build-ssx3-linux.sh" ]; then
        folder=$picked
      else
        folder="$picked/SSX3-PC"
      fi
    fi
  fi
fi
mkdir -p "$folder" || { echo "Couldn't make the folder $folder."; exit 1; }
folder=$(realpath "$folder")
# The build makes Linux programs and links there: drives formatted for Windows (exFAT, NTFS, FAT32)
# or mounted noexec can't hold them, so say so now rather than halfway through the build.
probe="$folder/.ssx3-probe-$$"
if ! { : > "$probe" && chmod 755 "$probe" && [ -x "$probe" ] && ln -s "$probe" "$probe.link"; } 2>/dev/null ||
   findmnt -no OPTIONS --target "$folder" 2>/dev/null | grep -qw noexec; then
  rm -f "$probe" "$probe.link"
  echo "SSX 3 can't go in $folder: that drive can't hold Linux programs (it is formatted for Windows,"
  echo "such as exFAT or NTFS, or mounted without permission to run programs). Choose a folder on your"
  echo "Linux drive, or on an SD card formatted by SteamOS."
  exit 1
fi
rm -f "$probe" "$probe.link"
mkdir -p "$(dirname "$remembered")" && printf '%s\n' "$folder" > "$remembered" || true
echo "==> Installing into $folder"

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
