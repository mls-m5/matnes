# DBG2: debug view in native and web

All data comes from side-effect-free views: `peek`, `NesPpu::peekVram`,
`oam()`, `paletteRam()`, `scroll()` and the mapper's/APU's inspection functions.
No panel call clocks the machine, makes bus cycles or changes open bus;
`test/debug_view_test.cpp` checks this. The only thing that writes is
the RAM search's **locks**, as explicit debugger writes to internal RAM
between pictures (`Machine::pokeRam`, no bus cycle).

## Shared model: `src/debug_view.*`

- **Pictures:**
  - `patternTables(ppu, palette)`: 256×128, both tables, with the chosen palette 0–7.
  - `nametables(ppu)`: 512×480, with the scroll window from `t` and fine X drawn
    in red (wrapping).
  - `paletteSwatches(ppu)`: the 32 palette entries.
- **Text:**
  - `cpuText`: PC, A, X, Y, P with the flags `NV-BDIZC`, SP, cycle and picture.
  - `ppuText`: CTRL, MASK, STATUS, `v`/`t`/`x`/`w`, line/dot and OAMADDR.
  - `oamText`: 64 lines.
  - `mapperText`: `IMapper::describeState()`. FME-7 shows command, `$6000`,
    PRG and CHR banks, CIRAM mode and IRQ counter/flags; NROM shows its
    profile.
  - `apuText`: the channels' output level, length, period and IRQ flags.
- **RAM:** `ramText` shows hex with `[..]` around bytes that changed since the previous
  picture. The session takes a RAM snapshot before every picture when debugging
  is on.
- **RAM search** (`RamSearch`, ST3's search part):
  - Starts with all 2048 addresses.
  - The filters changed, unchanged, increased, decreased and equal to a value, always
    compared with the previous filtering's snapshot (between pictures or
    steps).
  - Lock: `lock(address, value)` holds a value after every picture.
- **Stepping** in `EmulatorSession`: `stepInstruction()` runs CPU cycles to
  the next instruction boundary (even through DMA), and `stepPicture()` runs one picture.
- **The debug port** (`$401B`, DBG1) is connected to the session when debugging is
  on, and its text is shown in the panel.
- A custom 5×7 font (`drawText`, digits, A–Z and common characters) is used in
  native. It is the project's own, so it has no licensing issues.

## Native

| Key | Function |
|---|---|
| F1 | open/close the debug window (separate SDL window) |
| F2 / P | pause/resume |
| F3 | one step (instruction) |
| F4 | one picture forward |
| F6 | new RAM search |
| F7 / F8 / F9 / F10 | filter increased / decreased / changed / unchanged |

The window shows CPU, PPU, mapper, APU, RAM `$0000–$01FF` with changes,
search hits, the debug port's text, OAM in four columns, the palette, the pattern tables
(2×) and nametables with the scroll window. It updates four times per second
while running and immediately after a step. Locks are in the web panel and the API
but not yet on a key in native.

`matnes ROM --exit-after N --debug-snapshot OUT.ppm` writes the same
window picture to a file. This lets the window be checked without a display.

## Web

The checkbox *Show debug panel* opens an HTML side panel with the same
content:
- Pause, one step, one picture forward and resume.
- Palette, pattern tables with a selectable palette and nametables as canvases.
- Text for CPU, PPU, OAM, mapper, APU, RAM and the debug port.
- RAM search with filters, value, lock and unlock.

The panel is read 4 times per second while running and immediately after steps.
The WASM API is `matnes_set_debugging`, `matnes_step_instruction`,
`matnes_debug_text(0..6)`, `matnes_debug_image(0..2, palette)` with width and
height, `matnes_search_start`, `matnes_search_filter`,
`matnes_search_results`, `matnes_lock` and `matnes_unlock`.
The Pages smoke script tests the API: texts, picture sizes, one step, a search
that finds sprite X `$13` when B is held, and a lock that holds `$40`.
The web page has not been tried in a real browser here, since Chromium lacks
system libraries.

## Tests

`test/debug_view_test.cpp`:
- The panels leave clocks and open bus untouched.
- RAM highlighting of changed bytes.
- A search that finds an increasing counter (`$20`), a decreasing one (`$22`) and an
  equality value, plus locks that hold and release.
- Instruction steps.
- The scroll frame and the font.
