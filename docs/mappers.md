# Mappers

| iNES | Board | File | Notes |
|---|---|---|---|
| 0 | NROM | `src/cartridge.cpp` | 16/32 KiB PRG, 8 KiB CHR-ROM or CHR-RAM, 8 KiB diagnostic work RAM. |
| 1 | MMC1 (SxROM) | `src/mapper_mmc1.*` | MMC1B. Serial 5-bit writes; of writes on consecutive CPU cycles only the first counts. PRG modes 0-3, CHR 8 KiB or 2 x 4 KiB, mirroring, work RAM disable (PRG bank bit 4; on SNROM-style boards also CHR bank 0 bit 4). SUROM 512 KiB PRG. SOROM/SXROM RAM banking is not modelled. |
| 2 | UxROM | `src/mapper_discrete.*` | 16 KiB switchable at `$8000`, last bank fixed. |
| 3 | CNROM | `src/mapper_discrete.*` | 8 KiB CHR switch. |
| 4 | MMC3 (TxROM) | `src/mapper_mmc3.*` | MMC3C IRQ (see below). Work RAM protect bits ignored (nesdev advice for mapper 4). No four-screen boards yet. |
| 7 | AxROM | `src/mapper_discrete.*` | 32 KiB switch, one-screen CIRAM page from bit 4. |
| 69 | Sunsoft FME-7 / 5B | `src/mapper69.*`, `src/sunsoft5b.*` | Needs a known dump or `--board fme7` / `--board 5b` (they share the number). The 5B adds the PSG at `$C000`/`$E000` (see [audio](audio.md#sunsoft-5b-e3)); Gimmick! (Japan) is a known 5B dump. |

Mappers 0-7 load from the header alone: region from an NES 2.0 header or
a known-dump CRC (Mega Man 2 Europe is PAL), otherwise NTSC. `--board`
also accepts `mmc1`, `uxrom`, `cnrom`, `axrom` and `mmc3`.

Discrete boards have bus conflicts (latch = value AND ROM byte) only with
NES 2.0 submapper 2, as in Mesen.

## Performance hooks

Every mapper here returns `mappingFollowsWrites() == true`: banks and
mirroring change only through CPU writes and `loadState`, so the PPU caches
the 1 KiB CHR blocks (`chrWindow`) and nametable pages until the
cartridge's `mapGeneration()` changes.

## MMC3 scanline IRQ

The PPU reports every address it drives to `IMapper::ppuAddress` when the
mapper asks for it (`watchesPpuAddress`). For such a mapper the PPU runs
dot by dot instead of deferring dots (PI3 catch-up), so the IRQ is raised
at its own CPU cycle. `$2006` writes and `$2007` increments outside
rendering also put `v` on the bus.

A rise of A12 clocks the counter only after A12 was low for at least three
CPU cycles (M2 filter). The sprite pattern fetch of each slot is reported
on dot 263 + 8n, and of the background fetches the pattern-high one (two
dots after pattern low); with these points blargg's `mmc3_test_2` passes
1-clocking, 2-details, 3-A12_clocking and 5-MMC3. 4-scanline_timing passes
its scanline 0 checks but fails check 12 (scanline 239 with `$2000=$10`
one step early). 6-MMC3_alt tests the older MMC3A behaviour and fails, as
on MMC3C hardware.
