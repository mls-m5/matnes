# matnes on Raspberry Pi

The target is a **Raspberry Pi 4** (or 5) with 64-bit Raspberry Pi OS
(bookworm), connected to a TV. The Pi Zero 2 W works the same way but is
slower (see [performance](performance.md)).

## Install a release (easiest)

Download `matnes_VERSION_arm64.deb` from the project's GitHub Releases on the
Pi (64-bit Raspberry Pi OS bookworm, Pi 4 or 5) and install it:

```sh
sudo apt install ./matnes_VERSION_arm64.deb   # pulls in SDL2 and GLES from Raspberry Pi OS
matnes --console                              # the ROM list: Rostbit, the test programs, ~/roms, USB sticks
matnes-autostart tty1                         # optional: start it on the TV after boot (see below)
```

The package holds `matnes`, `matnes-check`, `matnes-asm`, `matnes-png2chr`,
the libretro core, the docs (`/usr/share/doc/matnes`), a menu entry and an
autostart that is off until you run `matnes-autostart tty1` (no desktop,
the same as the manual steps under *Starting directly without a desktop*) or
`matnes-autostart desktop`; `matnes-autostart off` undoes it. Remove
everything with `sudo apt remove matnes`. See [releases](releases.md).

## Building directly on the Pi (PI1)

```sh
sudo apt install build-essential cmake git libsdl2-dev libgles-dev
git clone --recursive <repo> matnes && cd matnes
cmake -S . -B build                  # Release is the default
cmake --build build -j4              # Pi 4: a few minutes; Zero 2 W: -j2 and preferably more swap
ctest --test-dir build -j4           # optional
build/matnes --version
```

## Cross-compiling from an x86 computer (PI1)

```sh
sudo apt install g++-aarch64-linux-gnu qemu-user-static
cmake -S . -B build/pi -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/aarch64-linux-gnu.cmake \
  -DMATNES_BUILD_GUI=OFF -DMATNES_STATIC=ON
cmake --build build/pi --parallel
ctest --test-dir build/pi -j4        # runs in qemu on x86, no binfmt needed
scp build/pi/matnes-check pi@raspberrypi.local:
```

- `MATNES_STATIC=ON` links the programs statically, so they need no
  aarch64 libraries on the build computer and no matching glibc on the Pi.
- The `matnes` window (SDL2 and GLES) is easiest to build directly on the Pi. When
  cross-compiling, the aarch64 versions of `libsdl2-dev` and
  `libgles-dev` (multiarch `:arm64`) are needed.
- The code has no architecture-specific part. The formats (savestates, recordings)
  are explicitly little endian, and the core does not assume that `char` is
  signed. The whole test suite is also run with `-funsigned-char` as on aarch64.

CI (`.github/workflows/ci.yml`, the `aarch64` job) cross-compiles the core and
the CLI statically for aarch64 and runs the full CTest in qemu on every push and PR,
so the Pi build never breaks unnoticed.

## Measuring

See [performance](performance.md#running-the-bench-on-a-raspberry-pi-zero-2-w).
The commands are the same on a Pi 4.

## Game console on the TV (PI4)

```sh
matnes --console                  # ROMs from ~/roms and USB sticks
matnes --console /media/pi/GAMES   # or any folders
```

- **Start:** console mode starts fullscreen in a ROM list in the pixel theme. It
  finds `.nes` files in `~/roms`, `~/ROMs`, on USB sticks under `/media/$USER`
  and `/mnt` (also one folder level down), or in the folders given.
- **Controls:** the D-pad or stick moves, A or the bottom button starts,
  and the keyboard works too. *Rescan* rereads after a USB stick
  has been inserted.
- **In game:** Select+Start (or Guide/Esc) opens the pause menu: save and
  load slot, button settings with the controller, picture rate, run-ahead and
  sprites. *Back to ROM list* returns to the list.
- **Safe shutdown:** *Shut down* in the list, then A once more as
  confirmation. Runs `systemctl poweroff` (can be changed with
  `MATNES_SHUTDOWN_COMMAND`). Save first if you want to keep your progress.
- **Audio:** goes to the system's default output, usually HDMI. For USB audio,
  choose the device in the Raspberry Pi OS sound settings (or `raspi-config` →
  System Options → Audio), or start with `SDL_AUDIODRIVER=alsa
  AUDIODEV=hw:1,0 matnes --console`.

### Starting directly without a desktop

Run matnes directly on the display via KMS/DRM. This gives the lowest latency and no
desktop.

1. `sudo raspi-config` → System Options → Boot / Auto Login → **Console Autologin**.
2. Add at the end of `~/.bash_profile`:

   ```sh
   if [ "$(tty)" = /dev/tty1 ]; then
       SDL_VIDEODRIVER=kmsdrm exec ~/matnes/build/matnes --console
   fi
   ```
3. Reboot. After *Shut down* the Pi powers off. With *Quit to desktop* you
   end up in the terminal.

With a desktop, `matnes --console` works as an ordinary program, for example
via an autostart entry.

### TV settings that decide how it feels

- **Game mode:** turn it on for the HDMI input. Otherwise the TV's
  picture processing often adds 50–150 ms. It is the most common reason
  emulators "lag strangely". Measure it with `examples/tests/latency.asm` if you like, see
  [latency](latency.md).
- **HDMI 50 or 60 Hz:**
  - *60 Hz* suits the default modes: Batman at 60 Hz on an NTSC machine, and Gimmick
    in *PAL locked* (one PAL picture per refresh, about 20 % faster).
  - For original speed in *exact PAL 50 Hz* without judder, set the TV output to
    50 Hz, for example by adding
    `video=HDMI-A-1:1920x1080@50` to `/boot/firmware/cmdline.txt`
    (on the same line). Remove it to go back to 60 Hz.
  - The pause menu's *Mode* chooses the mode per game. The window title and
    the debug view show the measured display rate.
- **Overscan:** if the picture edges are missing, turn off "overscan" or choose
  "Just scan"/"Screen fit" on the TV.

### Status

Everything above is built and tested without a display (the ROM list, the pause menu and
the settings have tests and picture outputs). On a real Pi 4 with a TV it is
**NOT TRIED**, since hardware is missing here.

### Graphics: OpenGL ES 3.0 or 2.0 (PI2)

The renderer uses only the OpenGL ES 2.0 subset (GLSL ES 1.00, an RGBA
texture, a vertex buffer, no VAO or texture storage). It therefore runs on the
Pi 4 (V3D, ES 3.1) as well as on the Pi Zero 2 W and older Pis (VideoCore IV,
ES 2.0), and on the web with WebGL 2 or WebGL 1.

- `matnes` asks for an ES 3.0 context and falls back to ES 2.0 if that fails.
  `MATNES_GLES=2` asks for ES 2.0 directly. The context in use is printed at
  start, e.g. `matnes: OpenGL ES 2.0 Mesa ...`; the web page shows it under
  *Info and debugger*.
- Without a desktop, `SDL_VIDEODRIVER=kmsdrm` (see above) runs fullscreen at
  the display's current mode, with vsync to the HDMI rate. Choose 50 or 60 Hz
  with `video=` as described under the TV settings; the picture pacing follows
  the measured rate.
- Tested here with Mesa's software renderer (llvmpipe), capped to a real ES
  2.0 context with `MESA_GLES_VERSION_OVERRIDE=2.0`: CTest `native_cli` draws
  the controller TROM through ES 2.0 and through ES 3.x, and both window
  pictures (`--screen-snapshot`, 768×720) are byte-identical. They also match
  the core's own picture pixel for pixel at 3×. In headless Chromium the page
  runs with WebGL 2 and, with `webgl2` hidden, with WebGL 1.
- **NOT TRIED** on real VideoCore IV or V3D hardware, or with kmsdrm on a TV.
