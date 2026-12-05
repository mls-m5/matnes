# matnes

NES emulator in development. See [TODO.md](TODO.md) for the game goals and the remaining work.

## License

matnes is free for noncommercial use (personal, hobby, study, research and
noncommercial organizations) under the [PolyForm Noncommercial License
1.0.0](LICENSE). Commercial use needs a separate license from the copyright
holder, Mattias Lasersköld. The test programs, the pixel font and a few
scripts are CC0, Rostbit is all rights reserved, and `libretro.h` is MIT; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Contributions are welcome; they need the [Contributor License Agreement](CLA.md)
(you keep your copyright). See [CONTRIBUTING.md](CONTRIBUTING.md).

## Installing

Releases on GitHub have a `.deb` for the Raspberry Pi 4/5 (`sudo apt install
./matnes_VERSION_arm64.deb`), a `.deb` and a `.tar.gz` for x86_64 Linux and a
Windows zip; see [docs/releases.md](docs/releases.md) and
[docs/raspberry-pi.md](docs/raspberry-pi.md).

## Building

```sh
cmake -S . -B build             # Release is the default: full speed for the games
cmake --build build --parallel
ctest --test-dir build --output-on-failure -j4
```

Without a build type the build is **Release** (with LTO). A Debug build
(`-DCMAKE_BUILD_TYPE=Debug`) is several times slower and cannot keep up with
a game at full speed. The window then warns "Emulation cannot keep up (Debug
build?)" with the measured ms per picture. `-DMATNES_BUILD_GUI=OFF` builds
only the core and the tools; by default the `matnes` window (SDL2 and OpenGL
ES 3) is built too.

## Playing

```sh
build/matnes GAME.nes                 # or GAME.zip; PACK.zip/ENTRY.nes for one of several, see docs/rom-files.md
build/matnes --console [ROM-DIR...]   # fullscreen ROM list for a TV (Raspberry Pi), see docs/raspberry-pi.md
```

| Player 1 | Player 2 | Function |
|---|---|---|
| `W` `A` `S` `D` or the arrow keys | keypad `8` `4` `2` `6` | direction |
| `K` | keypad `3` | A |
| `J` | keypad `1` | B |
| `Backspace` / right `Shift` | keypad `−` | Select |
| `Enter` | keypad `Enter` | Start |

Every button can be changed in the pause menu (`Esc`; on a controller
Select+Start or Guide). USB controllers work for players 1 and 2 and can be
plugged in while playing: known controllers use the standard layout, others
can be mapped freely. Other shortcuts, which can never become NES buttons:

| Key | Function |
|---|---|
| `Esc` | pause menu (buttons, mode, save slots, fullscreen, scaling, sprites, run-ahead, audio delay, audio output, version) |
| `F` / `Alt`+`Enter` | fullscreen (integer scaling with black borders, or fill in the menu) |
| `P`, `R` | pause, reset |
| `M` | picture rate: 60 Hz NTSC / PAL locked / exact PAL (saved per game) |
| `L` | the 8-sprites-per-line limit on/off (off by default; saved per game) |
| `0`–`9`, `F5`, `F9`, `Tab` | save slot, save, load, rewind (hold) |
| `F12` | start/stop recording |
| `F1`–`F4`, `F6`–`F8`, `F10`, `F11` | debugger window, stepping, RAM search and locks |

The sprite limit: with the limit off every sprite is drawn without flicker,
but everything the game itself sees (sprite overflow, sprite-0 hit) is as on
the hardware. Games that hide sprites on purpose with the limit need it on.

The web version has the same keys and controller support (Gamepad API). Drop a
`.nes` or `.zip` file on the page to play it. Opened ROMs are kept in the browser
(IndexedDB) under "Your ROMs" and are never uploaded. Everything else (our own
programs, save slots, rewind, recordings, button settings, picture rate,
run-ahead, the sprite limit and the debugger) is in the menu (`Esc`).

### Version

The version has the form `major.minor.step.hash[-dirty]` and is derived on
every build from `git describe --tags --long --dirty --match 'v*'`
(`cmake/matnes_version.cmake` writes `generated/matnes_version.h`):

- `major.minor` and the starting step come from the newest tag `vX.Y.Z`.
- `step` is Z plus the commits since the tag, and `hash` is the short commit
  hash; `-dirty` is added when the working tree has changes. Examples:
  `0.1.0.fc21cef` on the tag, later `0.1.7.abc1234-dirty`.
- Without git or a tag the version is `0.1.0.unknown`.

The header is only rewritten when the version changes, so an unchanged build
recompiles nothing.

The version (with the build type) is shown by `matnes --version`,
`matnes-check --version` and `matnes-asm --version`, in the window title and
the debugger and pause menus, and at the top of the web page. It is also
written as information (never checked on load) into savestates (the `INFO`
section, see `matnes-check state info`) and `.mnr` recordings (`emulator`).
The Pages build fetches the whole history (`fetch-depth: 0`) so the tag is
available; the tag must be pushed.
