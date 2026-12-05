# matnes on Raspberry Pi

The target is a **Raspberry Pi 4** (or 5) with 64-bit Raspberry Pi OS
(bookworm), connected to a TV. The Pi Zero 2 W works the same way but is
slower (see [performance](performance.md)).

## Ready-made SD card (easiest)

Each release has `matnes-VERSION-rpi-arm64.img.xz`: the official Raspberry Pi
OS Lite (64-bit, the newest at release time, currently trixie) with matnes and
everything it needs added. It boots straight into the game list on the TV,
without a desktop, in direct mode (KMS/DRM).

1. **Flash it** with [Raspberry Pi Imager](https://www.raspberrypi.com/software/):
   *Choose OS* → *Use custom* → the `.img.xz` file, choose the card, and answer
   **No** to "apply OS customisation settings" (the image brings its own).
2. **Add games:** put the card back in the computer. The drive called
   **bootfs** (any PC can open it) has a `roms` folder: copy `.nes` or `.zip`
   files there. Rostbit and the test programs are always included.
3. **Start the Pi** with the card, a TV on HDMI and a controller or keyboard.
   The first start sets everything up (a few minutes, no network needed; the
   TV shows which step it is on) and restarts once; from then on it starts the first game in `bootfs/roms`
   (A–Z), or the game list when that folder is empty. *Back to ROM list* in
   the pause menu shows the others.

Settings are in `bootfs/matnes/matnes.conf`, editable from any computer:
`rom=Rostbit.nes` starts that game, `rom=list` always shows the list;
`audio_device` fixes the sound output (empty: the HDMI port the TV is on, or
what you picked under *Audio out* in the pause menu);
`region`, `run_ahead`, `sprite_limit`, `display_mode` and `blend` match the
pause menu.
The HDMI mode is set to 1920×1080 at 60 Hz (`video=` in `bootfs/cmdline.txt`).

- **Boot splash:** instead of scrolling boot text the TV shows the matnes
  logo with a turning ring of dots until the game starts (from the second
  start on; the first start installs it). If matnes stops with an error, the
  splash goes away and the error text stays on screen (also in
  `~/matnes.log`). **Ctrl+Alt+F2** gives a text console with a login at any
  time (Ctrl+Alt+F1 back); kernel messages are on Ctrl+Alt+F3, everything in
  `journalctl -b` (`journalctl -u matnes` for the game's service).
- **Login:** user `matnes`, password `matnes` (SSH is off).
- **SSH for testing:** put an `authorized_keys` file (your public key, one
  per line) at the root of `bootfs`. At the next start matnes turns SSH on
  with those keys only (never a password); delete the file to turn it off. Ctrl+Alt+F2 gives
  a text console; tty1 always runs matnes.
- **Save files** (battery saves, slots) are kept on the Pi in
  `/home/matnes/roms`, because the boot partition is FAT and only root may
  write there; the games themselves are linked in from `bootfs/roms` at every
  start, so removing a game from the card removes it from the list.
- **Logs:** `bootfs/matnes/firstboot.log`.

**A card that already runs Raspberry Pi OS Lite (trixie or later):** copy
the release's `matnes-VERSION-rpi-boot.zip` onto its boot partition with

```sh
tools/pi-sdcard.sh /media/$USER/bootfs --payload matnes-VERSION-rpi-boot.zip    # Linux
python3 tools/rpi_image.py sdcard /Volumes/bootfs --payload matnes-…-rpi-boot.zip  # macOS
python tools\rpi_image.py sdcard E:\ --payload matnes-…-rpi-boot.zip             # Windows
```

(`--user`, `--password`, `--hdmi 1280x720@60` or `--hdmi ''` and
`--splash off` (the usual boot text) change the defaults). Games already in `roms` are kept. The next start installs matnes
and restarts into it.

**Building the image yourself** (Linux, no root; needs python3, mtools,
debugfs from e2fsprogs, xz and openssl, and about 4 GB of free space):

```sh
tools/pi-image.sh --deb matnes_VERSION_arm64.deb --out dist   # downloads the newest Lite image
tools/pi-image.sh --deb … --image 2026-12-05-raspios-trixie-arm64-lite.img.xz
```

How it works (`tools/rpi_image.py`):

- Only the FAT boot partition is changed, with mtools at its offset; the root
  partition is only read (`debugfs`) for the installed package list and the
  apt sources.
- The libraries matnes needs that Lite lacks (SDL2, GLES/EGL, Mesa with the
  V3D driver, about 40 packages, 50 MB) are resolved against that list from
  the image's own sources (Debian and archive.raspberrypi.com, the newest
  version, Debian version rules), checked against their SHA256 and put in
  `bootfs/matnes/debs` for an offline `dpkg -i`. `matnes/packages.txt` lists
  them.
- The first boot is Raspberry Pi OS's own **cloud-init** (`user-data`,
  `meta-data` on the boot partition): it creates the user, runs
  `matnes/firstboot.sh` (install, boot splash, `matnes.service`, `~/roms`)
  and restarts. Progress is shown on the TV: as text until Plymouth is
  installed, then on the splash. Afterwards cloud-init is switched off
  (`/etc/cloud/cloud-init.disabled`, it cost about 3 s per boot); a new
  `instance_id` (tools/pi-sdcard.sh) is noticed by `matnes/prestart.sh`,
  which switches it back on and restarts, so the setup runs again.
- **Start:** `matnes.service` (from `matnes/matnes.service.in`) runs
  `matnes/start.sh` as the user on tty1 right after the devices and sound
  are up, not after the network or a getty login (getty@tty1 is masked;
  Ctrl+Alt+F2 still has a login). Its `ExecStartPre` (`prestart.sh`, as
  root) waits at most 5 s for the HDMI connectors and lets Plymouth quit with
  `--retain-splash`, so the splash stays until matnes draws. matnes's output
  goes to `~/matnes.log` only; the service restarts matnes when it ends.
  Kernel messages go to tty3 (`console=tty3`), systemd's status lines are
  off (`systemd.show_status=false`). Under KMS/DRM matnes opens fullscreen in
  the screen's current mode (the `video=` mode) instead of a window, which
  SDL would have shown in the mode closest to the window size (1024x768).
- **Boot splash:** `cmdline.txt` gets `quiet splash loglevel=3 logo.nologo
  vt.global_cursor_default=0 plymouth.ignore-serial-consoles
  systemd.show_status=false` and
  `config.txt` `disable_splash=1` (no rainbow square). Plymouth (3 packages,
  about 280 KB) is installed with the libraries; `firstboot.sh` copies our
  theme (`packaging/rpi/plymouth/matnes`: Plymouth's script plugin, images
  drawn by `tools/rpi-splash.py` from the project font) and makes it the
  default, then rebuilds the initramfs once (the package's own rebuild is
  skipped) so the splash starts early. Restart and power off show it too,
  with "Restarting" / "Shutting down". Text on the splash is drawn from
  the theme's own glyph images (the project font), so Plymouth's label plugin
  (Pango, cairo and a font: 13 packages, 2 MB) is not needed. If matnes fails, `start.sh` switches
  the console back to text mode and shows the messages.
- The release workflow builds the image from the release's arm64 `.deb`,
  which is built on Debian 12 (bookworm) for the bookworm `.deb`. Raspberry
  Pi OS trixie runs it with its own, newer libraries (real SDL 2.32, not
  sdl2-compat; Mesa 26 from archive.raspberrypi.com). Building a second
  `.deb` on trixie would not change that: the SDL, GLES and Mesa that run are
  always the image's. So the image job instead checks exactly that: with
  `--verify on` every program of the `.deb` is started under qemu-aarch64
  against the image's own libraries plus the added packages, with
  `LD_BIND_NOW=1` so every symbol must resolve, and the job fails otherwise.
  (Locally with a probe program linked against SDL2, GLES and libstdc++: it
  ran and reported SDL 2.32.4, and it was refused when SDL2 was left out.)
  What the check cannot show is behaviour, e.g. kmsdrm under SDL 2.32 on the
  real display: that needs a real boot.

Checked here (2026-12-05) with the official 2026-12-05 trixie Lite image and
a stand-in `.deb` with the real package's dependencies: the partition layout,
the boot partition contents (mdir), `user-data` parsed with the image's own
PyYAML, `apt-get --simulate` with the image's dpkg status and no repositories
accepting all 42 packages (and refusing without SDL2), and `firstboot.sh` /
`start.sh` run against a stand-in file tree (install, autologin, profile
block written once, games linked and unlinked, `matnes.conf` with Windows
line endings, `rom=` found and not found). **Only a real boot can confirm**
that cloud-init runs the setup and restarts, the offline `dpkg -i` and
maintainer scripts, autologin and kmsdrm on tty1, the 1080p60 mode on the TV,
and the time the first start takes.

The boot splash (2026-12-05): the image builds with Plymouth resolved from
trixie (plymouth, libplymouth5, libevdev2: 278 KiB in the boot zip), the
patched `cmdline.txt` / `config.txt` are idempotent, and `firstboot.sh` with a
stand-in tree installs the theme, `matnes.service`, the getty mask and the
cloud-init switch; `prestart.sh` notices a new `instance_id`. The splash and
its hand-over were then seen on a real Pi 4; the service start, boot time,
first-boot progress and the error path need a real boot each time they change.

## Install a release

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
- **Audio:** *Audio out* in the pause menu lists the outputs (HDMI 0 is the
  port next to the power socket, HDMI 1, the headphone jack, USB sound cards)
  and switches at once; the choice is saved on this computer
  (`~/.config/matnes/display.txt`). If that output is gone at the next start,
  matnes uses the default and says so in the pause menu. `--audio-device NAME`
  (or `AUDIODEV`, `audio_device=` in matnes.conf) always wins; e.g.
  `matnes --console --audio-driver alsa --audio-device hw:1,0`. `matnes --help`
  lists every option and key.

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

Without a desktop SDL reads keyboards and controllers from `/dev/input`, which
needs the `input` group. Raspberry Pi OS puts its first user there; Ubuntu and
other desktop distributions do not, and the game then starts without input
(matnes prints a warning). Fix: `sudo usermod -aG input $USER`, then log out
and in again.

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

### When the game is slow or a warning shows

The window and the pause menu tell the two problems apart:

- **"Emulation too slow: X ms per picture, budget Y ms"**: the emulation
  itself does not fit (a Debug build says so). A Release build needs about
  9 ms per picture on a Pi 4, well under the 16.7 ms at 60 Hz.
- **"Display gives 30 Hz; set it to 60 Hz (1080p60)"** or **"Presenting takes
  X ms per refresh"**: the pictures do not reach the TV in time.

Causes and fixes for the second kind:

- **4K TVs:** a Pi 4 drives a 4K TV at 3840×2160 **30 Hz** by default. matnes
  then runs two pictures per refresh, so the game keeps full speed, and the
  title says `display 30 Hz: 2 pictures per refresh, blended`. *Blend* (pause
  menu, `--blend auto|on|off`) mixes the two pictures so flicker and
  transparency still show. A 60 Hz mode looks smoother, though:
  - In fullscreen and in `--console`, the pause menu row **DISPLAY** (or
    `--display-mode`) picks the mode. **auto** (the default) keeps the
    desktop mode if it is 50 Hz or more at 1080p or lower; otherwise it picks
    the largest 60 Hz mode at 1080p or lower, so it never keeps 4K@30 when
    the TV offers 1080p60. Under a desktop (X11, Wayland) auto keeps any
    desktop mode of 50 Hz or more, since mode switches there can show a black
    or striped picture. **desktop** never switches, and `1920x1080@60`,
    `1280x720@60` and so on are listed as the TV reports them. The choice is
    saved for this computer (`display.txt`); scaling stays integer.
  - For the whole system: add `video=HDMI-A-1:1920x1080@60` to
    `/boot/firmware/cmdline.txt` (on the same line), or choose 1920x1080 60 Hz
    in the desktop's screen settings.
- **Desktop compositor:** under the Wayland desktop every picture goes
  through the compositor. `matnes --console` started on tty1 with
  `SDL_VIDEODRIVER=kmsdrm` (see *Starting directly without a desktop* and
  `matnes-autostart tty1`) draws straight to the display and is the
  fastest path.
- **glFinish:** after each swap matnes waits for the GPU (`glFinish`), so at
  most one picture is queued (lower latency). If that wait makes presenting
  miss refreshes (more than 2 ms and more than 1.1 refreshes per present),
  matnes turns it off and says so on stderr. `MATNES_GL_FINISH=1` keeps it,
  and `=0` never uses it.

At start matnes prints the GL renderer, the display mode, the video driver
and the swap interval, e.g. `matnes: display 1920x1080@60 Hz (KMSDRM), swap
interval 1`. Every 10 s while slow it prints speed, emulation ms, present ms,
measured and nominal Hz and whether glFinish is on. Send those lines when
reporting a problem.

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
