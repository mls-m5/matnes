# Mappers

| iNES | Board | File | Notes |
|---|---|---|---|
| 0 | NROM | `src/cartridge.cpp` | 16/32 KiB PRG, 8 KiB CHR-ROM or CHR-RAM, 8 KiB diagnostic work RAM. NROM-368: 48 KiB PRG mapped linearly from `$4800` (file offset `$0800`), ROM instead of RAM at `$6000`. |
| 1 | MMC1 (SxROM) | `src/mapper_mmc1.*` | MMC1B. Serial 5-bit writes; of writes on consecutive CPU cycles only the first counts. PRG modes 0-3, CHR 8 KiB or 2 x 4 KiB, mirroring, work RAM disable (PRG bank bit 4; on SNROM-style boards also CHR bank 0 bit 4). SUROM 512 KiB PRG. SOROM/SXROM RAM banking is not modelled. |
| 2 | UxROM | `src/mapper_discrete.*` | 16 KiB switchable at `$8000`, last bank fixed. |
| 3 | CNROM | `src/mapper_discrete.*` | 8 KiB CHR switch. |
| 4 | MMC3 (TxROM) | `src/mapper_mmc3.*` | MMC3C IRQ (see below). Work RAM protect bits ignored (nesdev advice for mapper 4). No four-screen boards yet. |
| 5 | MMC5 (ExROM), basics | `src/mapper_mmc5.*` | PRG modes 0-3 with ROM/RAM banks and write protect, up to 64 KiB work RAM (default 64 KiB for iNES 1.0), CHR modes 0-3 with the A/B sets (8x16 sprites: sprites A, background B; the PPU brackets its sprite fetches), nametables from CIRAM, ExRAM or fill mode, ExRAM modes 0-3, multiplier, scanline IRQ from the PPU fetch stream (three equal nametable reads start a line; three idle CPU cycles end the frame). The CPU map forwards `$2000`/`$2001` writes (the chip snoops them). Not modelled: extended attributes (ExRAM mode 1), the vertical split, MMC5 audio. |
| 7 | AxROM | `src/mapper_discrete.*` | 32 KiB switch, one-screen CIRAM page from bit 4. A single 16 KiB PRG bank is mirrored. |
| 9 | MMC2 (PxROM) | `src/mapper_mmc2.*` | 8 KiB PRG at `$8000`, last three fixed. CHR latches set by the PPU's own fetches of `$0FD8`/`$0FE8` (exactly) and `$1FD8-$1FDF`/`$1FE8-$1FEF`; the bank changes from the next fetch. No CHR window cache (banks change on PPU reads); no IRQ, so deferred PPU dots stay exact. |
| 10 | MMC4 (FxROM) | `src/mapper_mmc2.*` | As MMC2 with 16 KiB PRG (last fixed), 8 KiB work RAM and the left latch on whole ranges. |
| 11 | Color Dreams | `src/mapper_discrete.*` | PRG 32 KiB from bits 0-1, CHR 8 KiB from bits 4-7. |
| 21, 22, 23, 25 | Konami VRC2 / VRC4 | `src/mapper_vrc24.*` | Register select from the board's address lines; without a submapper both wirings of a number are accepted (21: A1/A6 and A2/A7; 22: A1, A0 with CHR banks halved; 23: A0/A2 and A1/A3; 25: A1/A3 and A0/A2). Two 8 KiB PRG banks plus swap mode, eight 1 KiB CHR banks, four mirroring modes, 8 KiB work RAM, VRC4 IRQ (cycle or scanline mode with the 341/3 prescaler). |
| 28 | Action 53 | `src/mapper_action53.*` | Homebrew multicart board: `$5000-$5FFF` selects one of four registers (value & `$81`), `$8000-$FFFF` writes it. 32 KiB CHR-RAM in 8 KiB banks, one-screen/vertical/horizontal mirroring (bit 4 of the CHR and inner registers picks the page in one-screen modes), PRG as 32 KiB or either UNROM arrangement with a 32-256 KiB game inside the outer bank. Outer bank `$FF` at power-on. Agrees with Mesen2 and FCEUX. `other/test28.nes` (2012) stops at its test 2 ("bus conflict"): with mode `$00` and outer `$FF` written at `$FFF6` (ROM byte `$00`) it expects bank 0 at `$8000` and still the last bank at `$C000`. No conflict gives bank 30 at `$8000` (sub-check 2), and ANDing the write with ROM gives outer 0 and bank 1 at `$C000` (sub-check 3), so neither model passes; the test probably targets an earlier board revision. |
| 34 | BNROM / NINA-001 | `src/mapper_discrete.*` | BNROM: 32 KiB PRG latch. NINA-001 (more than 8 KiB CHR, or NES 2.0 submapper 1): registers at `$7FFD-$7FFF` in its 8 KiB RAM, two 4 KiB CHR banks. |
| 66 | GxROM | `src/mapper_discrete.*` | PRG 32 KiB from bits 4-5, CHR 8 KiB from bits 0-1. |
| 69 | Sunsoft FME-7 / 5B | `src/mapper69.*`, `src/sunsoft5b.*` | Needs a known dump or `--board fme7` / `--board 5b` (they share the number). The 5B adds the PSG at `$C000`/`$E000` (see [audio](audio.md#sunsoft-5b-e3)); Gimmick! (Japan) is a known 5B dump. |
| 71 | Camerica BF909x | `src/mapper_discrete.*` | `$C000-$FFFF` selects 16 KiB at `$8000` (last fixed); a write to `$9000-$9FFF` (BF9097, Fire Hawk) switches to one-screen mirroring from bit 4. |

Every mapper but 69 loads from the header alone. Region, first match wins:
a known-dump PRG+CHR CRC (`knownDumps` in `src/board_profile.cpp`: Mega Man 2,
Super Mario Bros. 3, Blaster Master Europe, DuckTales and Mega Man, Europe and
USA, checked against NES Directory), the NES 2.0 header's timing, a region tag
in the file name, otherwise NTSC. Name tags are read from `(...)` groups of the
zip entry, else of the file (`romfile::regionFromName`): Europe, E, PAL,
Australia, Germany, France, Scandinavia, Spain, Italy, Netherlands, Sweden, UK
mean PAL; USA, Japan, U, J, NTSC, Canada mean NTSC; both kinds or none mean no
hint. The load line then says `region=pal (filename hint)`. `--board`
also accepts `mmc1`, `uxrom`, `cnrom`, `axrom`, `mmc3`, `mmc2`, `mmc4`,
`colordreams`, `bnrom` (mapper 34), `gxrom`, `camerica`, `vrc`, `mmc5` and `action53`.

Tests are synthetic ROMs with each bank filled with its own number
(`test/mapper_*_test.cpp`), plus the public test ROMs below.

CHR-RAM size: the NES 2.0 header's (8 KiB-512 KiB), otherwise 8 KiB, on
every board with CHR banking (`chrRamBytes()`). MMC1 banks 16/32 KiB work
RAM like SOROM/SXROM.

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

## Public test ROMs used

Downloaded for local runs only, not in Git (licences vary per ROM).

| ROM | Source | Result |
|---|---|---|
| blargg `mmc3_test_2` 1-6 | github.com/christopherpow/nes-test-roms | 1-3 and 5 pass; 4 fails check 12; 6 (MMC3A) fails as expected |
| `mmc5test`, `mmc5test_v2` (CHR bank test) | same collection | Run and render; interactive, no automatic verdict |
| Holy Mapperel 0.03pre ("one of each" set, 30 ROMs) | github.com/pinobatch/holy-mapperel, zlib licence (Damian Yerrick) | See below |

### Holy Mapperel

Built locally with ca65/ld65 (cc65 2.19) and Pillow from the unmodified
source; the per-board ROMs were generated by a local port of its
`tools/make_roms.py` (same headers and bank layout). Each ROM ran 600
pictures in `matnes-check frames` and the result screen was read. The
source and ROMs stay out of Git.

Every supported board identifies itself correctly and reports
**DETAILED TEST RESULT: 0000** (all bank tests pass): NROM (CHR-ROM and
8 KiB CHR-RAM), CNROM, UNROM, AxROM (ANROM), BNROM, GNROM/MHROM, Color
Dreams (CHR-ROM and 32 KiB CHR-RAM), MMC1 SKROM/SJROM/SGROM/SNROM/SUROM/
SXROM (512 KiB PRG, 8 and 32 KiB RAM), MMC2 PNROM, MMC3 TGROM/TFROM/TLROM
(including 32 KiB CHR-RAM and the 1 MiB homebrew size), MMC4 FxROM (8 KiB
RAM and battery RAM), FME-7 JxROM (with `--board fme7`; NES 2.0 cannot tell
FME-7 from 5B either).

Fixed while doing this: CHR-RAM sizes from NES 2.0 headers (Color Dreams
with 32 KiB was detected as BNROM, MMC3 showed 8 KiB), MMC1 SOROM/SXROM
RAM banking, MMC3 accepting PRG up to 2 MiB.

Not supported, refused at load: mapper 28 (Action 53), 78.3 (Holy Diver),
118 (TxSROM), 180 (UNROM 74HC08). Open question: the NROM ROM with a
32 KiB CHR-RAM header reports "8K CHR ROM"; real NROM boards have at most
8 KiB of CHR, so this variant has no hardware meaning here.
