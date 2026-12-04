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

## Tests

`test/save_ram_test.cpp`: file names, the atomic round trip, the battery
flag, dirty tracking (RAM writes, not mapper writes; savestate loads),
size checks, and a counter program that increments `$6000` at every
power-on and keeps counting across two machines and through the session.
