#!/bin/sh
# Packages a configured and built matnes tree (Release, CMAKE_INSTALL_PREFIX=/usr)
# as a Debian package and a relocatable .tar.gz:
#
#   tools/package-linux.sh BUILD_DIR OUT_DIR VERSION
#
#   OUT_DIR/matnes_VERSION_ARCH.deb          sudo apt install ./matnes_VERSION_ARCH.deb
#   OUT_DIR/matnes-VERSION-linux-ARCH.tar.gz bin/, lib/, share/ (runs from anywhere)
#
# Depends: comes from dpkg-shlibdeps, so the package asks for the glibc and
# SDL2 versions of the system it was built on (Debian 12 bookworm in the
# release workflow = Raspberry Pi OS bookworm). Needs dpkg-dev.
set -eu
build="$1"
out="$2"
version="$3"
case "$version" in
[0-9]*) ;;
*) echo "package-linux.sh: the version must start with a digit (got '$version')" >&2; exit 2 ;;
esac
arch="$(dpkg --print-architecture)"
mkdir -p "$out"
out="$(cd "$out" && pwd)"
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT

# The installed tree, once for the package (/usr) and once relocatable.
DESTDIR="$stage/deb" cmake --install "$build" --prefix /usr >/dev/null
cmake --install "$build" --prefix "$stage/tar/matnes-$version-linux-$arch" >/dev/null

# Debian metadata.
doc="$stage/deb/usr/share/doc/matnes"
mkdir -p "$doc" "$stage/deb/DEBIAN"
cat > "$doc/copyright" <<'COPYRIGHT'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: matnes

Files: *
Copyright: Mattias Lasersköld
License: PolyForm-Noncommercial-1.0.0
 Free for noncommercial use; commercial use needs a separate license from the
 copyright holder. Full text: /usr/share/doc/matnes/LICENSE
 (https://polyformproject.org/licenses/noncommercial/1.0.0).

Files: usr/lib/*/libretro/*
Copyright: Mattias Lasersköld; libretro.h: 2010-2024 The RetroArch team
License: PolyForm-Noncommercial-1.0.0 and MIT (libretro.h, see THIRD_PARTY_NOTICES.md)

Files: usr/share/matnes/roms/Rostbit.nes
Copyright: Mattias Lasersköld, all rights reserved
License: may be distributed with matnes

Files: usr/share/matnes/roms/TROM*
Copyright: the matnes project
License: CC0-1.0
COPYRIGHT
cp "$doc/copyright" "$stage/tar/matnes-$version-linux-$arch/share/doc/matnes/copyright"

mkdir -p "$stage/shlibs/debian"
printf 'Source: matnes\n\nPackage: matnes\nArchitecture: any\n' > "$stage/shlibs/debian/control"
binaries=""
for file in "$stage"/deb/usr/bin/* "$stage"/deb/usr/lib/*/libretro/*.so "$stage"/deb/usr/lib/libretro/*.so; do
    # ELF programs and libraries only (matnes-autostart is a shell script).
    [ -f "$file" ] && [ "$(head -c 4 "$file" | tail -c 3)" = ELF ] && binaries="$binaries -e$file"
done
depends="$(cd "$stage/shlibs" && dpkg-shlibdeps -O $binaries 2>/dev/null | sed -n 's/^shlibs:Depends=//p')"
[ -n "$depends" ] || { echo "package-linux.sh: dpkg-shlibdeps found no dependencies" >&2; exit 1; }
# SDL opens EGL and ALSA at run time (dlopen), so dpkg-shlibdeps cannot see
# them: without libegl1 and Mesa's EGL vendor, kmsdrm and Wayland fail with
# "EGL not initialized"; without libasound2 there is no sound on a console.
depends="$depends, libegl1, libegl-mesa0, libasound2t64 | libasound2"
size="$(du -sk "$stage/deb/usr" | cut -f1)"
cat > "$stage/deb/DEBIAN/control" <<CONTROL
Package: matnes
Version: $version
Architecture: $arch
Maintainer: Mattias Lasersköld
Installed-Size: $size
Depends: $depends
Section: games
Priority: optional
Description: NES emulator with a TV-friendly ROM list
 matnes plays NES games (.nes and .zip) in a window or fullscreen, with
 controllers, save slots, rewind, run-ahead and battery saves. matnes --console
 opens a ROM list for a TV (Raspberry Pi), see /usr/share/doc/matnes.
 .
 Also contains matnes-check (headless runs and tests), matnes-asm and
 matnes-png2chr (the project's 6502 assembler and CHR converter), the libretro
 core, and the project's own game Rostbit and test programs.
 .
 Optional autostart (off by default): matnes-autostart tty1|desktop|off.
CONTROL

dpkg-deb --root-owner-group --build "$stage/deb" "$out/matnes_${version}_${arch}.deb" >/dev/null
tar -C "$stage/tar" -czf "$out/matnes-$version-linux-$arch.tar.gz" "matnes-$version-linux-$arch"
echo "$out/matnes_${version}_${arch}.deb"
echo "$out/matnes-$version-linux-$arch.tar.gz"
