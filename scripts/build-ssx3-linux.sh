#!/usr/bin/env bash
# SSX 3 PC port - builder for Linux.
#
# Builds the native Linux version from YOUR OWN original Xbox SSX 3 disc image. Nothing from the
# game is downloaded or included: the game code is recompiled on this PC from the default.xbe on
# your disc, and the game's files are copied from your disc next to the game.
#
# Usage: scripts/build-ssx3-linux.sh [--iso PATH] [--deps-zip PATH] [--no-menu] [--portable]
#   --iso: your SSX 3 disc image (.iso), or the extracted disc's folder (asked for with a file
#     dialog when left out).
#   --deps-zip: the build package from a file instead of the download (scripts/build-deps-package.ps1).
#   --no-menu: no SSX 3 entry in the app menu (for a launcher that installs and starts the game itself).
#   --portable: saves go in dist/SSX3/userdata next to the game instead of ~/.local/share/ssx3
#     (a portable.txt there; later builds keep it).
# Without a terminal (a launcher running it), missing build tools are installed through the desktop's
# password prompt (pkexec) instead of sudo.
# On SteamOS (Steam Deck) the system is read-only, so the build runs in a container (podman, part of
# SteamOS 3.5 and newer) that has the build tools; only the game itself lands outside it.
# SSX3_CONTAINER=1 does the same on any Linux.
# Exit codes, as build-ssx3.ps1's: 10-12 the copy of the game, 30-32 the build tools, 40 a download,
# 50 the build itself.
set -uo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
log="$root/build-ssx3-linux.log"
if [ -z "${SSX3_IN_CONTAINER:-}" ]; then exec > >(tee "$log") 2>&1; fi   # (in the container the script outside keeps the log)

# The releases this port is built for (the recompilation config matches exactly these): SHA-1 of
# default.xbe -> name. The same table as build-ssx3.ps1's and regen.py's.
declare -A supported=(
  [1ad088aae763854a54a3f61dc53b13b972debdd1]='SSX 3 (Europe) (En,Fr,De,Es), original Xbox'
  [f077e2884e4d72a7d1e06bcfe6075aebfe6e63ab]='SSX 3 (USA), original Xbox'
)
# Full, unpatched disc dumps: the media patch (one byte) makes them the supported default.xbe, as in
# build-ssx3.ps1's table: SHA-1 -> file offset, the byte found there, the byte the supported release has
# (only the copy in dist/SSX3/game changes).
declare -A repairable=(
  [ba876cc11ad38650eac9831b1c7f8c4dbf7c5ba9]='0x1740F3 7d eb'   # Europe, full disc dump
  [8906a2ab757a3941af9e6c90269017aedfe4e898]='0x17401B 7d eb'   # USA, full disc dump
)
# The build package (no game code), the same one build-ssx3.ps1 downloads: the toolkit with this
# port's patch is what Linux takes from it; SDL3, Vulkan and glslang come from the system.
deps_package=deps-10
deps_url="https://github.com/AmarilloNL/ssx3-recomp/releases/download/$deps_package/ssx3-$deps_package.zip"
dist="$root/dist/SSX3"

step() { printf '\n\033[36m==> %s\033[0m\n' "$*"; }
fail() { printf '\n\033[31mERROR: %s\033[0m\nDetails are in %s\n' "$1" "$log"; exit "${2:-50}"; }
# A command as root: sudo in a terminal (or when it needs no password), else the desktop's password
# prompt (pkexec), as when a launcher runs this without a window.
as_root() {
  if [ -t 0 ] || sudo -n true 2>/dev/null || ! command -v pkexec >/dev/null; then sudo "$@"; else pkexec "$@"; fi
}

iso= deps_zip= no_menu= portable=
while [ $# -gt 0 ]; do
  case "$1" in
    --iso|--game) iso=${2:-}; shift 2 ;;
    --deps-zip) deps_zip=${2:-}; shift 2 ;;
    --no-menu) no_menu=1; shift ;;
    --portable) portable=1; shift ;;
    *) fail "Unknown option: $1 (see the top of this script)" 50 ;;
  esac
done

if [ -z "${SSX3_IN_CONTAINER:-}" ]; then
  echo
  echo "  SSX 3 - native PC port builder for Linux"
  echo "  ----------------------------------------"
  echo "  You need your OWN legally obtained original Xbox copy of SSX 3 (Europe or USA), dumped to an ISO."
  echo "  This builder does not download any game code or data."
  echo "  It needs about 10 GB of free space, an internet connection, and 10-30 minutes the first time."
fi

pick_iso() {
  if [ -z "$iso" ]; then
    if command -v kdialog >/dev/null; then
      iso=$(kdialog --title 'Select your own SSX 3 (original Xbox) disc image' --getopenfilename "$HOME" '*.iso|Xbox disc image' 2>/dev/null)
    elif command -v zenity >/dev/null; then
      iso=$(zenity --file-selection --title='Select your own SSX 3 (original Xbox) disc image' --file-filter='Xbox disc image | *.iso' 2>/dev/null)
    fi
    [ -n "$iso" ] || fail "No disc image selected. Run it as: $0 --iso /path/to/SSX3.iso" 10
  fi
  # A launcher passes the place the copy was at when it was picked; if it moved since, the one last
  # built from is used (SSX 2012 issue #44).
  if [ ! -e "$iso" ] && [ -f "$root/.ssx3-disc" ]; then
    local saved
    saved=$(cat "$root/.ssx3-disc")
    if [ -e "$saved" ]; then iso=$saved; fi
  fi
  [ "$(basename "$iso")" = default.xbe ] && iso=$(dirname "$iso")
  iso=$(realpath "$iso" 2>/dev/null) && [ -e "$iso" ] || fail "Your copy of SSX 3 wasn't found: $iso" 10
  if [ -d "$iso" ]; then
    [ -f "$iso/default.xbe" ] || fail "That folder has no default.xbe: pick the extracted SSX 3 disc's folder, or the disc image (.iso)." 11
    [ -d "$iso/data" ] || fail "That folder has default.xbe but not the rest of the disc (the data folder): pick your whole extracted disc's folder, or the .iso." 11
  fi
  printf '%s\n' "$iso" > "$root/.ssx3-disc"
  echo "Using $iso"
}

# What happens after the build, outside the container: portable mode, app menu entry.
finish() {
  if [ -n "$portable" ] && [ ! -f "$dist/portable.txt" ]; then
    printf '%s\n' 'Saves are kept in the userdata folder here instead of ~/.local/share/ssx3.' \
      'Delete this file to use ~/.local/share/ssx3 again.' > "$dist/portable.txt"
  fi
  # Start menu entry (not with --no-menu: a launcher's install leaves the player's own entry alone).
  if [ -z "$no_menu" ]; then
    apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
    mkdir -p "$apps"
    cat > "$apps/ssx3-recomp.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=SSX 3
Comment=SSX 3 PC port
Exec="$dist/ssx3"
Path=$dist
Icon=$dist/ssx3.png
Categories=Game;
EOF
  fi
  echo
  printf '\033[32mDONE. Your game is in: %s\033[0m\n' "$dist"
  if [ -z "$no_menu" ]; then echo "Start it from your app menu (SSX 3) or with $dist/ssx3 (F1 opens the settings)."
  else echo "Start it with $dist/ssx3 (F1 opens the settings)."; fi
  if [ -f "$dist/portable.txt" ]; then echo "Saves are in $dist/userdata (portable)."
  else echo "Saves are in ${XDG_DATA_HOME:-$HOME/.local/share}/ssx3."; fi
}

# ---------------------------------------------------------------- 0. SteamOS: build in a container
# Ubuntu 24.04: a C library older than SteamOS's, so the game built in it runs on SteamOS itself.
# SDL3 isn't packaged there: built from source in the image and shipped next to the game. Made once;
# a new tag when this changes.
container_image='FROM docker.io/library/ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates build-essential cmake ninja-build clang python3 python3-venv pkg-config curl \
    libvulkan-dev glslang-dev glslang-tools libpng-dev libssl-dev \
    libx11-dev libxext-dev libwayland-dev wayland-protocols libxkbcommon-dev libdecor-0-dev libegl-dev \
    libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev libxrandr-dev libxi-dev \
    libxcursor-dev libxss-dev libxtst-dev libxfixes-dev && \
    rm -rf /var/lib/apt/lists/* && \
    curl -fsSL https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz | tar -xz -C /tmp && \
    cmake -S /tmp/SDL3-3.4.20 -B /tmp/sdl-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/sdl3 \
      -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF && \
    cmake --build /tmp/sdl-build && cmake --install /tmp/sdl-build && rm -rf /tmp/SDL3-3.4.20 /tmp/sdl-build'
if [ -z "${SSX3_IN_CONTAINER:-}" ] && { [ -n "${SSX3_CONTAINER:-}" ] || grep -qx 'ID=steamos' /etc/os-release 2>/dev/null; }; then
  step "Building in a container (SteamOS: the system stays as it is)"
  command -v podman >/dev/null || fail "podman is needed (SteamOS 3.5 and newer have it). Update SteamOS, then run this again." 30
  step "Select your SSX 3 (original Xbox) disc image"
  pick_iso
  # The container sees the source folder and your files, at the same paths as here.
  inner=(--iso "$iso") mounts=(-v "$root:$root" -v "$iso:$iso:ro")
  if [ -n "$deps_zip" ]; then
    deps_zip=$(realpath "$deps_zip") || fail "Build package not found: $deps_zip" 40
    inner+=(--deps-zip "$deps_zip"); mounts+=(-v "$deps_zip:$deps_zip:ro")
  fi
  tag=ssx3-build:$(printf '%s' "$container_image" | sha256sum | cut -c1-12)
  if ! podman image exists "$tag"; then
    step "Preparing the build container (once; it downloads about 500 MB)"
    printf '%s\n' "$container_image" | podman build -t "$tag" -f - || fail "Preparing the build container failed." 30
    # An older one (from an earlier version of this script) goes.
    podman images --format '{{.Repository}}:{{.Tag}}' | grep '/ssx3-build:' | grep -v ":${tag#*:}\$" |
      xargs -r podman rmi >/dev/null 2>&1 || true
  fi
  # (--init: closing the window stops the build too.)
  podman run --rm --init --security-opt label=disable -e SSX3_IN_CONTAINER=1 "${mounts[@]}" -w "$root" "$tag" \
    bash "$root/scripts/build-ssx3-linux.sh" "${inner[@]}" || exit $?
  finish
  exit 0
fi

# ---------------------------------------------------------------- 1. build tools
step "Checking build tools (missing ones are installed)"
need_cmds=(cmake ninja clang clang++ python3 pkg-config curl)
need_pkgs=(vulkan libpng libcrypto)
missing() {
  for c in "${need_cmds[@]}"; do command -v "$c" >/dev/null || return 0; done
  for p in "${need_pkgs[@]}"; do pkg-config --exists "$p" 2>/dev/null || return 0; done
  [ -n "${SSX3_IN_CONTAINER:-}" ] || pkg-config --exists sdl3 2>/dev/null || return 0
  [ -f /usr/include/glslang/Include/glslang_c_interface.h ] || return 0
  python3 -c 'import venv, ensurepip' 2>/dev/null || return 0
  return 1
}
if missing; then
  # Note: only the pacman list is tested (CachyOS); the apt and dnf lists follow the packages' names there.
  if command -v pacman >/dev/null; then
    cmd=(as_root pacman -S --needed --noconfirm cmake ninja clang python pkgconf curl sdl3
         vulkan-headers vulkan-icd-loader glslang libpng openssl)
  elif command -v apt-get >/dev/null; then
    cmd=(as_root apt-get install -y build-essential cmake ninja-build clang python3 python3-venv pkg-config curl
         libsdl3-dev libvulkan-dev glslang-dev glslang-tools libpng-dev libssl-dev)
  elif command -v dnf >/dev/null; then
    cmd=(as_root dnf install -y gcc-c++ cmake ninja-build clang python3 pkgconf-pkg-config curl
         SDL3-devel vulkan-loader-devel vulkan-headers glslang-devel libpng-devel openssl-devel)
  else
    fail "Please install: ${need_cmds[*]}, and the development files of SDL3, Vulkan, glslang, libpng and OpenSSL, then run this again." 30
  fi
  echo "  installing with: ${cmd[*]}"
  echo "  (you are asked for your password)"
  "${cmd[@]}" || fail "Installing the build tools failed." 30
  missing && fail "Still missing after installing: ${need_cmds[*]}, SDL3, Vulkan, glslang, libpng, OpenSSL, python3-venv." 30
fi
cmake_version=$(cmake --version | sed -n '1s/[^0-9]*\([0-9.]*\).*/\1/p')
[ "$(printf '%s\n3.20\n' "$cmake_version" | sort -V | head -1)" = 3.20 ] || fail "CMake 3.20 or newer is needed (found $cmake_version)." 30
echo "  cmake $cmake_version, clang $(clang -dumpversion): OK"

# Python 3 with capstone (the disassembler) runs the recompiler: in its own environment here, as
# distributions no longer let pip install into the system's Python. A system Python that already has it
# (the offline builder AppImage's) is used as it is: no download.
venv="$root/tools/venv"
if python3 -c "import capstone; assert capstone.__version__ == '5.0.7'" 2>/dev/null; then
  py=python3
else
  if ! "$venv/bin/python" -c "import capstone; assert capstone.__version__ == '5.0.7'" 2>/dev/null; then
    echo "  installing capstone 5.0.7 (the disassembler) into $venv"
    rm -rf "$venv"
    python3 -m venv "$venv" && "$venv/bin/python" -m pip install --disable-pip-version-check --quiet 'capstone==5.0.7' ||
      fail "Installing capstone (pip install capstone==5.0.7) failed." 32
  fi
  py="$venv/bin/python"
fi

# ---------------------------------------------------------------- 2. the player's disc
step "Select your SSX 3 (original Xbox) disc image"
pick_iso

# ---------------------------------------------------------------- 3. the build package
deps="$root/tools/ssx3-deps"
if [ "$(cat "$deps/.version" 2>/dev/null)" != "$deps_package" ]; then
  step "Getting the build package (the toolkit)"
  zip=$deps_zip
  if [ -z "$zip" ]; then
    zip=$(mktemp --suffix=.zip)
    curl -fL --progress-bar -o "$zip" "$deps_url" || fail "Downloading the build package failed (is this PC online?)." 40
  fi
  rm -rf "$deps"
  # (paths with \ as written by Windows' own zip tools are folders here too)
  "$py" -c '
import os, shutil, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
for i in z.infolist():
    name = i.filename.replace("\\", "/")
    if name.endswith("/") or ".." in name.split("/"):
        continue
    out = os.path.join(sys.argv[2], name)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with z.open(i) as src, open(out, "wb") as dst:
        shutil.copyfileobj(src, dst)
' "$zip" "$deps" || fail "Unpacking the build package failed." 40
  [ -n "$deps_zip" ] || rm -f "$zip"
  [ -f "$deps/xboxrecomp/CMakeLists.txt" ] || fail "The build package is incomplete (no xboxrecomp in it)." 40
  echo "$deps_package" > "$deps/.version"
else
  step "Build package already there"
fi

# ---------------------------------------------------------------- 4. the game's files
step "Copying the game's files from your disc"
game="$dist/game"
xbe="$game/default.xbe"
mkdir -p "$dist"
sha1() { sha1sum "$1" | cut -d' ' -f1; }
if [ -f "$xbe" ] && [ -n "${supported[$(sha1 "$xbe")]:-}" ]; then
  echo "  already there"
else
  rm -rf "$game"
  if [ -d "$iso" ]; then
    cp -r "$iso" "$game" || fail "Copying your extracted disc's files failed." 12
  else
    "$py" "$root/scripts/xdvdfs.py" extract "$iso" "$game" ||
      fail "Your disc image couldn't be read. Check it is a complete original Xbox SSX 3 disc image." 12
  fi
fi
fix=${repairable[$(sha1 "$xbe")]:-}
if [ -n "$fix" ]; then
  read -r off found orig <<< "$fix"
  if [ "$(od -An -tx1 -j $((off)) -N1 "$xbe" | tr -d ' \n')" = "$found" ]; then
    cp "$xbe" "$xbe.fix"
    printf "\\x$orig" | dd of="$xbe.fix" bs=1 seek=$((off)) conv=notrunc status=none
    if [ -n "${supported[$(sha1 "$xbe.fix")]:-}" ]; then
      mv "$xbe.fix" "$xbe"
      printf "  applied the media patch (one byte, at 0x%X) to this disc's default.xbe\n" $((off))
    else
      rm -f "$xbe.fix"
    fi
  fi
fi
sum=$(sha1 "$xbe")
[ -n "${supported[$sum]:-}" ] ||
  fail "This disc's default.xbe (SHA-1 $sum) isn't a release this port supports yet. Supported: ${supported[*]}." 11
echo "  ${supported[$sum]}"

# ---------------------------------------------------------------- 5. recompile + build
step "Recompiling SSX 3 for this PC (this takes a while)"
"$py" "$root/scripts/regen.py" --full --xbe "$xbe" --toolkit "$deps/xboxrecomp" ||
  fail "Recompiling the game failed." 50
rm -f "$game/default_analysis.json"   # the disassembler's, not the game's

step "Building the PC version"
build="$root/build-player-linux"
extra=()
if [ -n "${SSX3_IN_CONTAINER:-}" ]; then
  # SDL3 from the image, shipped next to the game (SteamOS has no SDL3 of its own to rely on)
  extra=(-DCMAKE_PREFIX_PATH=/opt/sdl3 '-DCMAKE_BUILD_RPATH=$ORIGIN' -DCMAKE_BUILD_RPATH_USE_ORIGIN=ON)
fi
CC=clang CXX=clang++ cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DXBOXRECOMP_DIR="$deps/xboxrecomp" "${extra[@]}" || fail "Configuring the build failed." 50
cmake --build "$build" && [ -x "$build/ssx3" ] || fail "The build failed." 50
cp -f "$build/ssx3" "$root/LICENSE" "$root/NOTICE" "$dist/"
[ -z "${SSX3_IN_CONTAINER:-}" ] || cp -fL /opt/sdl3/lib/libSDL3.so.0 "$dist/"
cp -f "$root/art/icon.png" "$dist/ssx3.png" 2>/dev/null || true
mkdir -p "$dist/licenses"
[ -d "$deps/licenses" ] && cp -rf "$deps/licenses/." "$dist/licenses/"
cp -f "$root/third_party/fonts/OFL.txt" "$dist/licenses/Nunito-OFL.txt"

[ -n "${SSX3_IN_CONTAINER:-}" ] && exit 0
finish
