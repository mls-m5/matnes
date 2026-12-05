# D1 and WEBDEMO: the frontends run the shared machine

## EmulatorSession (C++, shared)

`src/emulator_session.*` is the only emulation path for native and web.
It contains no GL, audio device, wall clock or file I/O; the frontend provides
time, buttons and ROM bytes.

- `load(bytes|RomData, RegionMode)` replaces the old machine. On error no
  machine remains, and `error()` explains why. A failed attempt can
  therefore not leave a tick loop running against a destroyed machine.
- `RegionMode::Hz60` is the **default** (the owner's decision in F): NTSC machine for all
  ROMs, including the European ones. `Pal50` gives the PAL machine, and `Profile` gives
  the board profile's region.
- `advance(now)` emulates the pictures that are due according to `FramePacer` and
  returns their count. `stepPicture()` runs exactly one picture. Every picture has a hard
  cycle budget; if it is exceeded the machine is unloaded.
- `setPaused`, `reset` and `unload` release all buttons. Pause and reload
  reset the regulator, so no catch-up running happens.
- `setBetweenPictures(hook)` is the only place where the frontend may save or
  load state, record input or fill a rewind buffer (ST3). It is
  called after every complete picture, never in the middle of one.
- The audio queue comes with E4; it should be reset in the same places.

### FramePacer: locked to the display

Every display refresh adds `elapsed time × pictures/s` to a debt and runs
the rounded number of pictures (0–2). The remainder is clamped to ±0.45. The effect:

- **60 Hz mode on 60 Hz (or 59.94 Hz):** exactly one new picture per refresh,
  without gaps or duplicates. The machine runs 0.17 % slower than 60.0988 Hz,
  and audio is resampled to the actual speed when it exists (E4/F).
- **120/144 Hz:** each picture is shown more than once and none is skipped.
- **PAL on 60 Hz:** about 500 pictures in 600 refreshes. On 50 Hz it is
  exactly one per refresh.
- **Late callback or hidden tab:** at most 2 pictures and no storm.

The picture rate is computed as `master / ppuDivider / dots per picture`: NTSC
60.0988 and PAL 50.0070 pictures/s. Full measurement of presentation
(step F) remains; this is D1's foundation.

## Native: `matnes`

```sh
matnes                      # the test pattern as before
matnes ROM.nes [--region 60hz|pal|profile] [--exit-after N]
```

- Keyboard: arrow keys, `X` = A, `Z` = B, right Shift/Backspace = Select,
  Enter = Start, `P` pause, `R` reset, Esc quits. The buttons are released when
  the window loses focus.
- The first SDL controller also works: D-pad or left stick. The
  bottom face button is B and the right one A.
- The loop reads input, runs `advance(now)`, draws the latest complete picture and
  calls `SDL_GL_SwapWindow` with vsync. Without vsync (e.g. offscreen) the
  loop waits 1 ms instead of spinning.
- `--exit-after N` quits after N pictures and prints the picture number, RAM
  `$0010..0013` and `$6000`.

CTest `native_cli` (when `MATNES_BUILD_GUI=ON`) runs the real frontend loop
headless with `SDL_VIDEODRIVER=offscreen`:
- The A1 smoke test gives `pictures=5 $0010=42`.
- The TROM program `controller` passes the self-test (`$6000=00`) in both
  60 Hz and PAL mode.
- A missing ROM gives an error.

## Web

**Page layout (owner feedback, 2026-12-04).** The page is kept simple: the NES
screen in the middle with four buttons under it (Pause, Reset, Fullscreen,
Menu), a one-line status, a large drop zone ("Drop a .nes file here or click
to choose") and the list "Your ROMs". Everything else is in the **menu
drawer** (Menu button or `Esc`) in collapsible sections: Programs, States and
recordings, Picture and sprites (picture rate, scaling, run-ahead, sprite
limit), Buttons, Help, and Info and debugger (performance line, ROM
description, debug panel switch). Choosing a program closes the drawer. A
`.nes` file can be dropped anywhere on the page. On phone widths (< 600 px)
the buttons form a 2×2 grid, the drawer covers the screen, and scaling
defaults to "fill" (integer steps would leave a small picture). With integer
scaling the framed canvas is sized to exactly the largest whole multiple of
256×240 device pixels that fits (2× on a 1280×900 window, 3× on 1920×1200),
so there is no black margin inside the frame; the stage may grow to 1100 px.

**Your ROMs.** Every opened file that parses as iNES is kept in the browser's
**IndexedDB** (database `matnes`, store `roms`, keyed by the PRG+CHR CRC, so a
file is kept once) and listed on the next visit, newest first, with a Remove
button each. IndexedDB instead of localStorage because ROMs are 40 KiB–1 MiB
of binary data, and localStorage only holds a few MiB of strings (base64 would
fit only a handful). Files whose mapper is not implemented yet are kept too,
so they work once the mapper exists. Nothing is ever uploaded. If IndexedDB is
unavailable (some private modes) the list is simply hidden.

**Zipped ROMs.** The drop zone and file chooser take `.nes` and `.zip`. A zip
with several games shows a chooser over the screen (Esc or Cancel keeps the
running game); the unpacked `.nes` is stored under its CRC with the zip's
name. See [ROM files](rom-files.md).

**Unknown mapper 69 dumps.** FME-7 and Sunsoft 5B share mapper 69 and an iNES
file has no region, so a mapper 69 dump that is not in the known-dump table
(`romfile::needsBoardChoice`) needs a choice: board FME-7 or Sunsoft 5B,
machine NTSC or PAL. Known dumps such as the Batman releases and Gimmick!
never ask.
- Web: a chooser over the screen (Start or Cancel; Esc cancels and keeps the
  running game). The choice is stored with the ROM's IndexedDB record and used
  on the next start; *Choose the board again* under Info and debugger changes
  it. API: `matnes_needs_board_choice`, and `matnes_load_explicit` with board
  2 = Sunsoft 5B.
- Native: the console launcher shows the four combinations and Cancel (Back
  returns to the list). On the command line, `matnes --board fme7|5b --region
  ntsc|pal GAME` (the error message prints this command). The choice is saved
  per PRG+CHR CRC in `boards.txt` in the configuration directory. For such a
  game the M key switches the chosen machine between NTSC and PAL.
- Tests: `launcher_test` (the board rows, Back, Cancel, the returned
  profile), `native_cli` (the message, `--board` without a region, the start
  with `--board fme7 --region pal`, remembered without flags, on the own
  FME-7 TROM) and the browser check (chooser, then remembered after a
  reload).

**Hidden page.** When the page is hidden (another tab, a minimised window, a
phone switching apps: `visibilitychange`, `pagehide`, `freeze`) the game
pauses, the AudioContext is suspended and the battery save is written. On
return it resumes without catching up (the session restarts its pacer). If the
browser keeps the sound suspended until a gesture, a "Paused – tap to
continue" overlay asks for one. A game the player paused stays paused. The
browser check emulates hiding and showing and checks the picture number, the
AudioContext state and the overlay.

**Load errors.** A ROM that does not start shows a box over the screen with
the reason, for example "Could not start Mega Man 2.nes: Unsupported mapper 1
(MMC1); ...", and the machine stays stopped instead of falling back to the
demo. The page adds common mapper names (MMC1, UxROM, CNROM, MMC3, AxROM, ...)
to the core's message. `OK` or `Esc` closes the box.

**Phone: touch controls (`web/touch.js`).** A D-pad, B, A, Select and Start
drawn over the page, shown on touch screens (`(pointer: coarse)`) or as chosen
in Menu > Buttons > Touch controls (on touch screens / always / off). Pointer
events with capture give multi-touch: a finger that starts on the D-pad picks
one of eight 45-degree sectors around its centre (a small dead centre) and can
slide between directions and off the pad; a finger on a button follows what is
under it, so it slides from A to B. Pressed parts light up, and a new press
vibrates for 12 ms where `navigator.vibrate` exists (can be turned off). Size
(60-160 %) and opacity (15-100 %) are saved in `localStorage` (`matnes-touch`).
The mask goes through `playerMask(0)` in `app.js`, ORed with the keyboard and
the Gamepad API. Portrait: the controls sit under the picture (D-pad and A/B,
Select/Start below). Landscape: the header goes, the picture is centred at the
height that fits, the D-pad is on the left and A/B on the right (fixed, with
the safe-area insets). Fullscreen on a touch screen takes the whole page and
locks the screen to landscape where the browser allows it (`pwa.js`).

**Installable web app (`web/manifest.json`, `web/pwa.js`, `web/sw.js`).** The
manifest names the app matnes, `display: fullscreen`, `orientation: any`, with
icons drawn by `tools/make_web_icons.py` (32×32 pixel art scaled up; a
maskable variant with a safe margin). The build writes the matnes version into
the site's `sw.js` (`cmake/web_service_worker.cmake`, after every link), so a
new build is a new service worker with its own cache (`matnes-VERSION`). The
worker precaches the site, answers the site's files from that cache (offline,
and never a mix of versions) and drops older caches when it activates. The
first install takes over silently; a later version waits and the page shows
"A new version of matnes is ready" with Reload/Later, so it never switches
under a running game. Builds of the same commit share a version (a `-dirty`
build is not a new worker): clear the site data when testing local changes.

**Phone check.** `tools/web-touch-check.cjs SITE OUT` runs headless Chromium
with mobile emulation (touch, 412×915 and 915×412): controls shown, D-pad
right, slide to up-right and up, a second finger on A, sliding it to B,
release, Start, the size setting, the manifest, the service worker, an offline
start, the update prompt and the switch to the new cache, both layouts, and
no controls on a desktop. Screenshots: `touch-portrait.png`,
`touch-landscape.png`, `touch-update.png`. Run here 2026-12-05 with the shared
`/pis/tools/browser` Chromium (`LD_LIBRARY_PATH` must include its `runtime`
and `runtime/al2023/lib`): passed.

**Browser check.** `tools/web-browser-check.cjs SITE OUT SMOKE.nes` drives a
real headless Chromium (Playwright; `MATNES_PLAYWRIGHT`/`MATNES_CHROMIUM`
choose the module and binary). It covers the menu, the mapper-1 message (a
generated empty header), a dropped ROM, "Your ROMs" over a reload and Remove,
no sideways scrolling at 390 px, and no page errors. It writes screenshots
(desktop, menu, error, ROM list, phone, phone menu) to OUT. It is not in CI,
since CI has no browser runtime set up. Run here 2026-12-04 with the shared
`/pis/tools/browser` Chromium (SwiftShader WebGL2): passed.

- WEBBDEMO program menu: the page loads WASM and starts **Rostbit** at once.
  A row of buttons (`#program-list`) chooses between Rostbit and the TROM
  programs (controller, palette, background, scroll, sprites, sprite0, apu,
  latency, pal-ntsc), each with a one-line description. CMake embeds the
  sources of `examples/game`, `examples/lib` and `examples/tests` in the WASM
  file system (`--embed-file`, Python tools excluded), and
  `matnes_build_program(i)` assembles them with the same assembler and
  PNG-to-CHR code as `matnes-asm`/`matnes-png2chr` (Rostbit is byte-identical
  to the native build). No host tool is needed in the Emscripten build and no
  ROM file is published. The page then starts the bytes like an opened ROM, so
  the per-game picture rate, sprite limit, recordings and savestates work.
  API: `matnes_program_count()`, `matnes_program_name(i)`,
  `matnes_program_about(i)`, `matnes_build_program(i)` (address of the iNES
  bytes, 0 on error) and `matnes_program_size()`. TROM fme7 is not in the menu
  because mapper 69 needs an explicit board profile. The older
  `matnes_load_demo` (controller from `web_demo_rom.h`) stays for the replay
  API and the tests.
  `tools/web-smoke.cjs` builds and runs every program and replays
  `test/rostbit-game.mnr` in WASM to the won boss fight (score 007630).
- `requestAnimationFrame` calls `matnes_frame(t)`, which emulates according to
  the regulator and draws the latest complete game picture with the same GL renderer as
  native. The renderer is rebuilt on every load, so an old picture is never
  shown for a new machine.
- The keyboard is the same as native. `blur` and a hidden tab release all
  buttons. Pause/Resume and Reset are available as buttons.
- Picture rate: 60 Hz (default), 50 Hz PAL or the board profile's region. The choice
  applies to the next ROM.
- The file picker remains, and ROM files never leave the browser.
- API: `matnes_load(data, size, choice)` (0 = 60 Hz, 1 = PAL, 2 = profile),
  `matnes_load_demo`, `matnes_frame`, `matnes_step_pictures`,
  `matnes_set_buttons`, `matnes_set_paused`, `matnes_reset`, `matnes_region`,
  `matnes_pictures_per_second`, `matnes_picture_number`,
  `matnes_picture_checksum`, `matnes_read_ram`, `matnes_description` and
  `matnes_error`.

The Pages smoke script (Node, without WebGL):
- A1 via the web API with all three choices. An unknown choice gives an error.
- The demo in 60 Hz and PAL: a non-empty picture after 20 pictures. When B is held for 30
  pictures the sprite moves from 120 to 148–151 (C4 through the web API).

In a real browser: see the browser check under "Web" above.

## Tests

`test/emulator_session_test.cpp`:
- Picture rates per region.
- 600 of 600 at 60 and 59.94 Hz, 120/144 Hz without skips, PAL on 60 and
  50 Hz, plus late callback and pause.
- Session loading, region choice, pause that releases buttons and an invalid ROM.

## ST3 in the frontends: quick save, rewind and recording

The logic lives in `EmulatorSession`, so native and web share it. Everything happens
**between pictures** via agent3's `saveMachineState`/`loadMachineState` (ST1) and
`Recording`/`InputRecorder` (ST2). There are no special cases in the core.

- **Slots:** ten slots in memory (`saveSlot`, `loadSlot`, `importSlot`).
  An invalid state, wrong ROM or wrong region gives an error and leaves both
  the machine and the slot untouched. Loading releases the buttons and empties
  the audio queue.
- **Rewind:** one state every 120th picture (2 s at 60 Hz) in a ring
  of 60 (about 2 minutes, ~130 KB per state). Each `rewindStep()` goes one
  state back; the oldest point remains.
- **Recording:** `startRecording()` saves a start state, ROM CRC and
  region, and then the buttons the frontend actually set per picture.
  `stopRecording()` gives `.mnr` text. `play(recording)` checks ROM and
  region, loads the start state and drives the buttons until the recording has
  ended; meanwhile live input is ignored.

### Native

| Key | Function |
|---|---|
| 0–9 | choose slot (shown in the window title) |
| F5 / F9 | save / load slot; also saved as `ROM.slotN.mnss` next to the ROM and read from there if the slot is empty |
| Tab (hold) | rewind, about 6 states per second |
| F12 | start/stop recording, which is written to `ROM.N.mnr` |
| F11 / Shift+F11 | lock the RAM search candidates (at most 16) at their current value / unlock all |

`matnes ROM --play REC.mnr` plays back a recording. The RAM search filters
are F7 increased, F8 decreased, F10 unchanged and Shift+F10 changed; F9 loads a
slot.

### Web

The browser itself uses F5 and F9, so the web has buttons instead:
- Slot, Save, Load and Download (`.mnss`), plus uploading a
  state.
- *Hold to rewind*.
- *Record*: on stop the `.mnr` file is downloaded.
- Uploading an `.mnr` plays it back.

Everything stays in the browser until the user downloads it.

### Tests

`test/session_state_test.cpp`:
- A slot restores RAM and the machine hash. An empty slot and an out-of-range
  index give errors.
- A broken upload is rejected without anything changing.
- Rewind depth and return to pictures 240 and 120.
- A recording made from set buttons plays back in another session to an identical
  machine hash. Live input is ignored during playback, and a wrong ROM CRC is rejected.

`native_cli` plays back a recording from `matnes-check frames --record`
through the real native loop. The Pages smoke script tests slots,
the downloaded bytes as an upload, a broken upload, rewind, and
recording and playback in WASM.

Remaining in ST3, outside the frontends: `matnes-check state save|load|info|diff`
and dumps per memory region.

## F: smooth picture pacing, measurement and choice per game

**Pacer:** `FramePacer` in `EmulatorSession` is the shared C++ pacer
for native and web. It only changes the ratio between emulated and real
time, never the number of CPU/PPU cycles or mapper IRQs per picture. Audio follows
the actual speed via E4's rate follower (±0.5 %).

**Modes** (`RegionMode`):

| Mode | Machine | Picture rate |
|---|---|---|
| `auto` (default) | per the board profile's presentation hint | |
| `60hz` | NTSC | 60.10 pictures/s, one per refresh on 60 Hz (±0.5 %) |
| `pal-locked` | PAL | **one PAL picture per display refresh** at 50/60 Hz and every other at 100/120 Hz. No judder; on 60 Hz the game runs about 20 % faster |
| `pal` | PAL | exactly 50.007 pictures/s (original). On 60 Hz every fifth presentation is repeated |
| `profile` | the board profile's region | its own rate |

The default comes from a **presentation hint in the board profile** (B5), not
from game-specific emulation code:
- Batman (Europe) → `60hz`, because the HUD is sprites.
- Mr. Gimmick (Scandinavia) → `pal-locked`, because the FME-7 IRQ for
  the status bar is counted in PAL cycles: the split lands on line 190 in PAL but on
  line 224 on an NTSC machine (agent3's D3 pass).
- Unknown PAL dumps → `pal-locked`, which is always safe.
- NTSC dumps → `60hz`.

In `pal-locked`, `FramePacer` measures the display's refresh interval (first
measurement immediately, then a moving average; pauses are ignored) and runs one picture per
refresh up to about 75 Hz, otherwise one picture every other refresh. The audio generator gets
the speed factor (`setSpeed`, e.g. 60/50.007 ≈ 1.2), so that PCM is resampled to
real time: 3 s gives 144 000 samples at 48 kHz, not 172 800.

The mode is switched with `M` in native (60 Hz → PAL locked → exact PAL) and with the selector
on the web. Switching restarts the game, since the region is part of every
state, and the choice is **saved per game** (PRG+CHR CRC):
- native: `region-choices.txt` in `$MATNES_CONFIG_DIR`,
  `$XDG_CONFIG_HOME/matnes` or `~/.config/matnes`. `--region` saves, and a
  later start without the flag uses the choice.
- web: `localStorage`.

**Display:**
- native: the window title shows the machine's region and mode, the measured display rate
  (moving average of the swap intervals) and the speed factor (new pictures per second ÷
  the machine's picture rate).
- web: the status bar shows the same information plus emulation time.

**Measurement (native):** separate `StageTiming` for emulation (`advance`), drawing
including any texture upload, and swap. Mean, p95 and max are printed on
exit, as is the presentation log (presentations, new pictures, repeats
and skipped pictures). With blocking vsync, presentation and waiting
cannot be told apart in the swap time. A browser callback is not proof of physical
scanout. `ScreenFrames` keeps two buffers and the renderer one texture, which
is only uploaded for a new picture.

**Tests** (`test/presentation_test.cpp`, injected timestamps through the
real session and machine):

| Mode | Display | Result |
|---|---|---|
| 60 Hz | 60 Hz | 600 presentations = 600 new pictures, 0 repeated, 0 skipped |
| 60 Hz | 120 / 144 Hz | 600–602 new, presentations ≈ 2× / 2.4×, 0 skipped, at most 1 picture per refresh |
| PAL | 50 Hz | 500 new, 0 repeated |
| PAL | 60 / 100 Hz | 499–501 new, 0 skipped |
| 60 Hz | one callback 100 ms late | at most 2 pictures in that refresh, at most 1 skipped |
| 60 Hz | 30 s hidden tab | no catch-up (at most 2 pictures in one refresh) |
| PAL locked | 60 Hz | 600 new = 600 presentations, 0 repeated, 0 skipped |
| PAL locked | 50 / 100 / 120 Hz | one picture per refresh / every other, 0 skipped |

The cases with 120/144/100 Hz, late callback and hidden tab run for 2 s (Debug builds
are slow); 60 Hz, PAL at 60 Hz and PAL locked at 60 Hz run the full 10 s.

`native_cli` checks that the choice is remembered and that the report exists.
Remaining (G): check on a real display that European games in 60 Hz mode
do not get misplaced FME-7 splits or VRAM writes that spill into
the picture.

## UX: controllers, button settings, fullscreen, theme and sprite limit

All logic lives in the frontend code. The core, replays and golden files are not affected.

**Buttons** (`src/input_config.*`, platform-neutral and tested):
- Player 1: W/A/S/D with the arrow keys as an alternative, K = A, J = B,
  Backspace or right Shift = Select, Enter = Start.
- Player 2: the numeric keypad (8/2/4/6, 3 = A, 1 = B, − = Select,
  Enter = Start).
- No default button collides with the hotkeys (Esc, P, R, M, F, L, Tab,
  0–9, F1–F12), and `isReservedKey` prevents them from being bound.
- Native saves in `input.txt` in the configuration directory, the web in
  `localStorage`.

**Controllers (native):**
- All joysticks are opened on hotplug, and the first two become players 1 and 2.
- Controllers in SDL's database get the standard layout (bottom button = B, right = A).
  Unknown controllers are read as a raw `SDL_Joystick` with button, hat and
  axis bindings. Without a hat the first stick steers.
- The pause menu opens with Esc, Select+Start (all controllers) or Guide.

**Web:** Gamepad API for two players, with standard mapping or a custom layout.

**Pause menu (native, `src/frontend_menu.*`):** drawn in 256×240 with the project's own
pixel font over the dimmed game picture. It contains:
- resume, mode, save slot, save and load
- buttons for players 1 and 2 (keyboard or controller, "press a
  button", restore defaults)
- fullscreen, scaling, sprites, reset game and quit
- version and build type

`matnes --menu-snapshot OUT.ppm` writes the menu as a picture.

**Fullscreen:** F or Alt+Enter in native and on the web. The mouse pointer is hidden.
Integer scaling with black borders is the default, and "fill" is an option (saved in
`display.txt` and `localStorage` respectively).

**Web theme:** dark page, retro-style panels and buttons, and the font
`web/matnes-pixel.ttf`. The font is the project's own (CC0) and is built by
`tools/make_pixel_font.py` from the same 5×7 glyphs as native, plus ÅÄÖ and
others. No external CDNs are used. The menu drawer has scaling, the
sprite limit and the button table; Fullscreen is always visible.

**Sprite limit:** off by default in the frontends, so all sprites are drawn without
flicker. Sprite evaluation, the overflow flag with the diagonal bug,
sprite-0 hit and all CPU-visible timing are always as on the hardware: only
drawing changes, and the extra sprites are read via the side-effect-free `peekVram`.
The setting is in the pause menu, on the web, as `--sprite-limit on|off` and on
the L key. It is saved per game (`sprite-limits.txt` / `localStorage`).
The core, the tests, TROM, checkpoints and G replays run with the limit on
(hardware mode). `ppu_sprites_test` shows that all 12 sprites on a line are visible with
the limit off while `$2002` overflow and sprite-0 hit are unchanged.

**Build type and speed warning:** without a build type the build is Release.
`--version` and the menu show the build type. If the game runs below 0.98 of
full speed for at least 2 s, the window (top of the picture, title, pause
menu, stderr) and the web page say which problem it is: "Emulation too slow:
X ms per picture, budget Y ms" (plus "(Debug build)" in a Debug build), or
"Display gives N Hz; set it to 60 Hz" / "Presenting takes X ms per refresh"
when the pictures do not reach the display. Displays below 45 Hz (a 4K TV at
30 Hz) get two pictures per refresh (three below 22 Hz), so the game keeps
full speed, with the last two pictures blended (*Blend*: auto, on, off). See
the Raspberry Pi guide for display modes (`--display-mode`, the DISPLAY menu
row) and the glFinish switch. Tests: `presentation_test` (30, 29.97 and 25 Hz
in 60 Hz, PAL-locked and PAL modes: full-speed picture counts, at most 2-3
per refresh, blending only then), `display_modes_test` (what auto picks),
`frontend_menu_test` (the DISPLAY and BLEND rows, scrolling) and
`native_cli`, which runs the window with `MATNES_SIMULATE_HZ=30` (a test aid
that paces the loop like a 30 Hz display) and requires about 30 presentations
for 60 pictures.

**Not tried:** the native window and the web page with a real display, keyboard
and controller. The web page, its font and the WebGL2 picture have been rendered in
headless Chromium (see the browser check above), but not on real hardware.
