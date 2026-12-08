#!/usr/bin/env bash
# Makes the offline builder AppImage (ssx3-builder-x86_64.AppImage) for a release. Run on a Linux PC with
# podman, git and curl, from a checkout of this repository:
#
#   scripts/appimage/make-builder.sh --deps-zip PATH [--ref REF] [--out FILE]
#     --deps-zip: the release's build package (ssx3-deps-N.zip, as build-ssx3-linux.sh uses).
#     --ref: the commit or tag whose source goes in (default HEAD).
#     --out: the AppImage to write (default ./ssx3-builder-x86_64.AppImage).
#
# What goes in: the Ubuntu 24.04 build environment build-ssx3-linux.sh uses on SteamOS (its container
# image) plus squashfs-tools and capstone; the source at REF; the build package; static proot and
# bubblewrap; the AppImage runtime (for the game file it makes); SOURCES.txt (every bundled package's
# version and where its source is). No game code or data. Downloads are pinned and checked here, at make
# time; the builder itself never goes online.
set -euo pipefail

# Pinned downloads: URL and SHA-256
runtime_url=https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
runtime_sha=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
proot_url=https://github.com/proot-me/proot/releases/download/v5.5.0/proot
proot_sha=db185300a9daabbce86aca7632d8c7fdc4249f6f153171954013b70c5f491ec0
bwrap_url=https://github.com/containers/bubblewrap/releases/download/v0.13.1/bubblewrap-0.13.1.tar.xz
bwrap_sha=0e85c8702248b8dd64144f594147553650cdd0e4c951690345faace79c217c4d
alpine=docker.io/library/alpine:3.22          # builds the static bubblewrap
sdl3_src=https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz

root=$(cd "$(dirname "$0")/../.." && pwd)
deps_zip= ref=HEAD out=$PWD/ssx3-builder-x86_64.AppImage
while [ $# -gt 0 ]; do
  case "$1" in
    --deps-zip) deps_zip=$(realpath "$2"); shift 2 ;;
    --ref) ref=$2; shift 2 ;;
    --out) out=$(realpath -m "$2"); shift 2 ;;
    *) echo "Unknown option: $1" >&2; exit 2 ;;
  esac
done
[ -f "$deps_zip" ] || { echo "--deps-zip: the build package (ssx3-deps-N.zip) is needed" >&2; exit 2; }
for c in podman git curl sha256sum; do command -v "$c" >/dev/null || { echo "$c is needed" >&2; exit 2; }; done
step() { printf '\n\033[36m==> %s\033[0m\n' "$*"; }

cache=${XDG_CACHE_HOME:-$HOME/.cache}/ssx3-make-builder
mkdir -p "$cache"
fetch() {   # fetch <url> <sha256>: the file, downloaded once and checked
  local f=$cache/${1##*/}
  [ -f "$f" ] && echo "$2  $f" | sha256sum -c --quiet 2>/dev/null && { echo "$f"; return; }
  curl -fsSL -o "$f.part" "$1" && echo "$2  $f.part" | sha256sum -c --quiet && mv "$f.part" "$f" && echo "$f"
}

step "Downloads (pinned)"
runtime=$(fetch "$runtime_url" "$runtime_sha")
proot=$(fetch "$proot_url" "$proot_sha")
bwrap_tar=$(fetch "$bwrap_url" "$bwrap_sha")

step "The build environment (Ubuntu 24.04, as build-ssx3-linux.sh's container)"
base_text=$(git -C "$root" show "$ref:scripts/build-ssx3-linux.sh" | sed -n "/^container_image='/,/'\$/p" | sed "1s/^container_image='//; \$s/'\$//")
[ -n "$base_text" ] || { echo "No container_image in build-ssx3-linux.sh at $ref" >&2; exit 2; }
base_tag=ssx3-build:$(printf '%s' "$base_text" | sha256sum | cut -c1-12)
podman image exists "$base_tag" || printf '%s\n' "$base_text" | podman build -t "$base_tag" -f -
extra="FROM localhost/$base_tag
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends python3-pip squashfs-tools && \\
    pip3 install --break-system-packages --no-cache-dir capstone==5.0.7 && rm -rf /var/lib/apt/lists/*"
tag=ssx3-builder-rootfs:$(printf '%s\n%s' "$base_text" "$extra" | sha256sum | cut -c1-12)
podman image exists "$tag" || printf '%s\n' "$extra" | podman build -t "$tag" -f -

work=$(mktemp -d "$cache/make.XXXXXX")
trap 'rm -rf "$work"' EXIT
app=$work/AppDir
mkdir -p "$app/rootfs" "$app/source" "$app/deps" "$app/bin" "$app/licenses"

step "Static bubblewrap (from its release source)"
podman run --rm -v "$bwrap_tar:/src.tar.xz:ro" -v "$app/bin:/out" "$alpine" sh -euc '
  apk add -q build-base meson ninja-build pkgconf libcap-dev libcap-static linux-headers xz >/dev/null
  mkdir /b && tar -xJf /src.tar.xz -C /b --strip-components=1 && cd /b
  LDFLAGS=-static meson setup -Dprefer_static=true --default-library=static -Dselinux=disabled -Dman=disabled \
    -Dtests=false -Dbash_completion=disabled -Dzsh_completion=disabled build >/dev/null
  ninja -C build >/dev/null && strip build/bwrap && cp build/bwrap /out/bwrap'
file "$app/bin/bwrap" | grep -q "statically linked" || { echo "bubblewrap is not static" >&2; exit 1; }
cp "$proot" "$app/bin/proot"
chmod +x "$app/bin/proot" "$app/bin/bwrap"

step "The build environment's files"
c=$(podman create "$tag")
podman export "$c" | tar -x -C "$app/rootfs" --exclude='dev/*'
podman rm -f "$c" >/dev/null
rm -rf "$app/rootfs"/var/cache/apt/* "$app/rootfs"/var/lib/apt/lists/* "$app/rootfs"/usr/share/doc/* \
  "$app/rootfs"/usr/share/man/* "$app/rootfs"/usr/share/info/*

step "The source ($ref) and the build package"
git -C "$root" archive "$ref" | tar -x -C "$app/source"
version=$(git -C "$root" describe --tags --always "$ref")
echo "$version" > "$app/source/VERSION"
cp "$deps_zip" "$app/deps/"
cp "$runtime" "$app/runtime-x86_64"
cp "$app/source/scripts/appimage/builder-AppRun" "$app/AppRun"
chmod +x "$app/AppRun"
cp "$app/source/art/icon.png" "$app/ssx3-builder.png"
ln -s ssx3-builder.png "$app/.DirIcon"
printf '%s\n' '[Desktop Entry]' 'Type=Application' 'Name=SSX 3 builder' \
  'Comment=Builds the SSX 3 PC port from your own disc, offline' 'Exec=AppRun' 'Icon=ssx3-builder' \
  'Categories=Game;' 'Terminal=true' > "$app/ssx3-builder.desktop"
cp "$app/source/LICENSE" "$app/licenses/ssx3-recomp-LICENSE"
cp "$app/source/NOTICE" "$app/licenses/ssx3-recomp-NOTICE"

step "SOURCES.txt"
{
  echo "Where the source of everything bundled in this builder ($version) is."
  echo
  echo "The build environment: Ubuntu 24.04 packages (made $(date -u +%Y-%m-%d)). Each package's source, by"
  echo "name and version, is in the Ubuntu archive and kept for good at https://snapshot.ubuntu.com/"
  echo "(for example https://snapshot.ubuntu.com/ubuntu/$(date -u +%Y%m%dT000000Z)/pool/)."
  echo "SDL3 3.4.20 (in /opt/sdl3), built from $sdl3_src"
  echo "capstone 5.0.7 (Python), https://pypi.org/project/capstone/5.0.7/#files"
  echo "proot v5.5.0 (bin/proot, GPL-2.0), $proot_url ; source https://github.com/proot-me/proot/archive/refs/tags/v5.5.0.tar.gz"
  echo "bubblewrap 0.13.1 (bin/bwrap, LGPL-2.0+), built static against musl/libcap in $alpine from $bwrap_url"
  echo "AppImage type-2 runtime 20251108 (MIT), $runtime_url ; source https://github.com/AppImage/type2-runtime/tree/20251108"
  echo "The SSX 3 port itself: source/ (MIT), https://github.com/AmarilloNL/ssx3-recomp/tree/$version"
  echo
  echo "Ubuntu packages (package version source-package source-version):"
  podman run --rm "$tag" dpkg-query -W -f '${Package} ${Version} ${source:Package} ${source:Version}\n'
} > "$app/SOURCES.txt"

step "Packing"
podman run --rm -v "$work:$work" "$tag" \
  mksquashfs "$app" "$work/image" -comp zstd -Xcompression-level 19 -root-owned -noappend -quiet
cat "$runtime" "$work/image" > "$work/out.AppImage"
chmod +x "$work/out.AppImage"
mv -f "$work/out.AppImage" "$out"
printf '\n\033[32mMade %s (%s, %s)\033[0m\n' "$out" "$version" "$(du -h "$out" | cut -f1)"
