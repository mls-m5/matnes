# Battery saves (.sav)

Boards with battery-backed work RAM keep it between sessions in a save
file. The board profile decides: the iNES / NES 2.0 battery bit for
header-identified boards (MMC1, MMC3, ...), or the known-dump table
(src/board_profile.cpp). NROM never has a battery. None of the current
reference dumps (Batman, Mr. Gimmick, Mega Man 2) has one.

## Core API

- `Cartridge` / `EmulatorSession`: `hasBatteryRam()`, `batteryRam()` (the
  whole work RAM, every bank), `batteryRamDirty()` (a CPU write to
  `$6000-$7FFF` or a savestate load since the last save),
  `markBatteryRamSaved()`, and `loadBatteryRam(bytes)`, which copies the
  file in only when the size matches (otherwise nothing changes).
- `src/save_ram.h`: `saveRamPath(rom)` gives `Game.sav` for `Game.nes` and
  `Game.zip.sav` for `Game.zip` (any non-`.nes` name gets `.sav` appended);
  `readSaveRam` (nothing if there is no file) and `writeSaveRam`, which
  writes a temporary file and renames it, so a crash never leaves a half
  save.
- Savestates still contain the RAM, as before. Loading one marks the
  battery RAM dirty, so the next save writes what the game now holds.

## Frontends

- Native: after `load()`, read `saveRamPath(romPath)` and call
  `loadBatteryRam()`; when `batteryRamDirty()`, write `batteryRam()` and
  call `markBatteryRamSaved()`: on unload, on quit and periodically (for
  example every 10 s of play).
- Web: the same through IndexedDB, keyed by the PRG+CHR CRC32
  (`prgChrCrc32`), with the same load, unload and periodic points.
- libretro: `RETRO_MEMORY_SAVE_RAM` is the battery RAM (RetroArch writes
  `.srm` itself); boards without a battery report none.
- `matnes-check frames ... --sav FILE.sav` loads the file before running
  (if it exists) and writes it afterwards when the RAM changed.

## In the frontends (implemented 2026-12-04)

- **Native window and console launcher** (`src/battery_saver.*`, used by
  `desktop_main.cpp`): `attach()` after every load reads the `.sav` next to
  the ROM (`Game.sav`, `Game.zip.sav`, `Pack.zip.Entry.sav` for one game of a
  zip with several). `flush()` writes it when the RAM changed: before another
  game loads, on returning to the ROM list, before an M (mode) restart, about
  every 10 s of play (after a presented picture), and on every way out of the
  program (a guard object, so quit, window close and `--exit-after` all
  write). A `.sav` of the wrong size is neither loaded nor overwritten; write
  errors are printed and the game goes on. stderr says `battery save ... new /
  loaded / written`.
- **Web:** IndexedDB store `saves` (database version 2) keyed by the PRG+CHR
  CRC. The page reads the save before starting a game and loads it right
  after `matnes_load*`; it writes it about every 10 s when the RAM changed,
  before any other load or restart, and when the tab is hidden or closed.
  Saves stay when a ROM is removed from "Your ROMs". *Export .sav* and
  *Import .sav* under States move it as a file (an import resets the game so
  it reads the save like at power-on; a wrong size is refused). Exports:
  `matnes_has_battery`, `matnes_battery_dirty`, `matnes_battery_ram`,
  `matnes_battery_size`, `matnes_battery_saved`, `matnes_load_battery`.
- Tests: `battery_saver_test` (written only when changed, the 10 s tick, read
  back and counting on across two sessions, a wrong-size file kept intact, no
  file for boards without a battery) and the browser check (export after the
  first start, restored after a page reload, import, wrong size refused). The
  native window was checked by hand with the same generated MMC1 counter ROM:
  1, then 2 after a restart, and `Counter.zip.sav` for the zipped copy.

## Tests

`test/save_ram_test.cpp`: file names, the atomic round trip, the battery
flag, dirty tracking (RAM writes, not mapper writes; savestate loads),
size checks, and a counter program that increments `$6000` at every
power-on and keeps counting across two machines and through the session.
