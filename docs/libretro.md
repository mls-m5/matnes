# LR1: libretro core

`matnes_libretro` is matnes as a [libretro](https://www.libretro.com) core
for RetroArch and other libretro frontends. It is a thin layer
(`src/libretro_core.cpp`) over `EmulatorSession`, the same emulation code as
the native and web frontends. The API header is vendored as
`lib/libretro/libretro.h` (MIT, the RetroArch team).

## Build and install

```sh
cmake -S . -B build/rel -DCMAKE_BUILD_TYPE=Release
cmake --build build/rel --target matnes_libretro   # build/rel/matnes_libretro.so
cp build/rel/matnes_libretro.so ~/.config/retroarch/cores/
retroarch -L ~/.config/retroarch/cores/matnes_libretro.so game.nes
```

The option `MATNES_BUILD_LIBRETRO` (on by default, not for Emscripten)
builds it. The core links a position-independent copy of the core library
(`matnes_core_pic`) so the executables keep the faster non-PIC build, and
exports only the `retro_*` functions. The same CMake build makes the
`.dll`/`.dylib` on Windows/macOS and the Pi's `.so` (aarch64).

### Raspberry Pi 4 (aarch64)

Cross-compile with the PI1 toolchain (docs/raspberry-pi.md), dynamically
linked so the core can be loaded (`MATNES_STATIC` must stay off for it):

```sh
cmake -S . -B build/pi -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/aarch64-linux-gnu.cmake \
  -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build/pi --target matnes_libretro   # build/pi/matnes_libretro.so
```

Checked under qemu (aarch64, g++ 12): the `.so` exports only the 25
`retro_*` functions and needs only libc, libm, libstdc++ and libgcc_s; the
CTest `libretro` and the full suite pass; Mega Man 2 (USA) driven through
the aarch64 core gives a picture 900 byte-identical to the x86 core.
Copy it to `~/.config/retroarch/cores/` on the Pi.

## Behaviour

- `retro_run`: reads both joypads, steps exactly one picture, sends the
  picture as XRGB8888 (256x240, aspect 4:3) and the picture's PCM as int16
  stereo at 48 kHz, from the same mixer as the other frontends (5B
  included). Opposite directions pressed together are dropped.
- Timing: the machine's own picture rate (NTSC 60.0988 Hz, PAL 50.007 Hz).
  In "PAL locked to 60 Hz" the core declares 60 Hz and a sample rate raised
  by 60/50.007, so the frontend plays PAL pictures one per refresh with the
  audio sped up to match, as the native frontend does.
- Savestates: the ST1 bytes (`saveMachineState`), length-prefixed and
  padded to a fixed size per game (`retro_serialize_size`). A refused state
  leaves the running game untouched.
- Memory: `RETRO_MEMORY_SYSTEM_RAM` and a memory map of the 2 KiB internal
  RAM at `$0000-$07FF` (mirrored to `$1FFF`), for cheats and
  RetroAchievements. `RETRO_MEMORY_SAVE_RAM` is the battery-backed work RAM
  of battery boards (RetroArch stores it as `.srm`); `retro_cheat_set`
  codes are not applied.

## Core options

| Key | Values | Effect |
|---|---|---|
| `matnes_region` | Auto, 60 Hz (NTSC machine), PAL locked to 60 Hz, PAL 50 Hz | Region and speed mode, as in the native frontend; applies when the game is (re)loaded. Auto takes the known dump's hint (Batman Europe and Mr. Gimmick: PAL locked). |
| `matnes_sprite_limit` | hardware, off | `off` draws more than eight sprites per line (drawing only). |
| `matnes_expansion_level` | 0.0-2.0 (default 1.0) | Sunsoft 5B audio level (docs/audio.md). |

## Tests

CTest `libretro` (`test/libretro_test.cpp`) loads the built library with
`dlopen` and acts as a frontend: system and AV info, 60 pictures of the
example ROM with the exact sample count for emulated time, a serialize /
run / unserialize / run round trip with an identical picture, a refused
corrupt state, the RAM map, and the PAL and PAL-locked options.

Checked locally: Mega Man 2 (USA) driven through the core with Start on
the same pictures as `matnes-check frames --hold` gives a byte-identical
picture 900 (the stage select). RetroArch itself was not available in the
build environment; testing it on desktop and on the Pi remains.
