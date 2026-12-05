# Releases

`.github/workflows/release.yml` builds, tests and attaches the packages to a
GitHub Release.

- **On a pushed tag** `vX.Y.Z` (`git tag v0.2.0 && git push origin v0.2.0`):
  a draft release is created, every package is built and tested, then
  `SHA256SUMS` is added and the release is published. The package version is
  the tag without the `v`. The program's own version string comes from
  `git describe` and starts with the same numbers (`0.2.0.<hash>`).
- **By hand** (Actions → Release → Run workflow): the same build, kept as a
  *draft* test release named `test-build-N`, never published. Delete it when
  done.

| File | For | Built on |
|---|---|---|
| `matnes_VERSION_arm64.deb` | Raspberry Pi 4/5, 64-bit Raspberry Pi OS bookworm | `ubuntu-24.04-arm` runner, `debian:bookworm` container |
| `matnes-VERSION-linux-arm64.tar.gz` | the same files, runs from any folder | same |
| `matnes_VERSION_amd64.deb` | x86_64 Debian 12, Ubuntu 23.04 and later | `ubuntu-24.04`, `debian:bookworm` container |
| `matnes-VERSION-linux-amd64.tar.gz` | same | same |
| `matnes-VERSION-windows-x64.zip` | Windows 10/11 x64 | `windows-latest`, MSYS2 MinGW-w64, SDL2, ANGLE |
| `SHA256SUMS` | `sha256sum -c SHA256SUMS` | |

Building inside `debian:bookworm` makes the `.deb` ask for bookworm's glibc,
SDL2 and GLES versions (`dpkg-shlibdeps`), which are Raspberry Pi OS
bookworm's. Every Linux job runs the whole CTest suite (the window through
SDL's offscreen driver), installs its own `.deb` and runs a TROM from
`/usr/share/matnes/roms`. The Windows job runs CTest without the window test
(no display) and starts the packaged `matnes-check.exe` with only
`C:\Windows\system32` on the PATH, so the zip carries every DLL it needs. CI
(`ci.yml`, job `windows`) runs the same Windows build on every push.

## Contents

`cmake --install` defines the layout (see the end of `CMakeLists.txt`), and
`tools/package-linux.sh BUILD OUT VERSION` turns it into the `.deb` and the
`.tar.gz`:

- `bin/`: `matnes`, `matnes-check`, `matnes-asm`, `matnes-png2chr`,
  `matnes-autostart` (Linux; on Windows also the DLLs)
- `lib/<triplet>/libretro/matnes_libretro.so` (Windows: `bin/matnes_libretro.dll`)
- `share/matnes/roms/`: Rostbit and the TROM test programs. `matnes --console`
  lists them next to `~/roms` and USB sticks. They are the only ROMs bundled.
- `share/doc/matnes/`: README, `docs/` and `copyright`
- `share/applications/`: a menu entry (the ROM list) and a hidden one that
  opens `.nes`/`.zip` files
- `lib/systemd/user/matnes-console.service`: autostart with the desktop,
  **not enabled**; `matnes-autostart tty1|desktop|off|status` switches the
  autostart on or off.

## Checked locally (2026-12-04)

`tools/package-linux.sh` on an x86_64 Debian bookworm build: the `.deb`
metadata (`Depends: libc6 (>= 2.34), libgcc-s1, libgles2, libsdl2-2.0-0 (>=
2.0.12), libstdc++6`), its file list, and the unpacked `.tar.gz` started with
`matnes --console` listing Rostbit and the TROMs from its own `share/`.
`matnes-autostart tty1` and `off` were tried on a scratch home directory. The
arm64 package, the Windows zip and the workflow itself run only on GitHub (no
arm64 SDL2, MinGW or Windows here). Notes:

- `ubuntu-24.04-arm` runners are free for public repositories; a private
  repository needs a paid plan or a self-hosted arm64 runner (or change the
  job to qemu).
- The license is PolyForm Noncommercial 1.0.0 (`LICENSE`, `THIRD_PARTY_NOTICES.md`); both are installed in `share/doc/matnes`, and the Windows zip also carries the DLLs' license files.
- Windows has not been tried on a real PC.
