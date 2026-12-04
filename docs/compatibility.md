# Game compatibility: corpus, harness and matrix

A broad, repeatable check of how matnes runs freely available test ROMs and
homebrew. Nothing from the corpus is committed: `tools/compat-fetch` downloads
it into `.tmp/compat-roms` (outside git), and `tools/compat-run` runs it.

```sh
python3 -I tools/compat-fetch                 # nes-test-roms + homebrew releases
python3 -I tools/compat-run --out build/compat # about 90 s with 16 jobs
python3 -I tools/compat-run --sprite-limit off --out build/compat-nolimit
```

`compat-run` writes `build/compat/results.json`, `matrix.md` and
`contact.png` (thumbnails of the last picture, numbered as in the matrix, 12
per row). Per ROM it records:

- the header (mapper, PRG/CHR size, battery);
- **blargg protocol** ROMs (`$6000` status with the `DE B0 61` signature): a
  6M-cycle run detects the protocol, a 400M-cycle run gives **pass** or
  **fail** with the ROM's own text;
- otherwise pictures 60, 300 and 900 with Start held at pictures 120-125 and
  400-405: **black** (one colour in all three), **static** (pictures 300 and
  900 identical: usually a finished test's result screen or a title waiting
  for input), **runs** (they differ);
- **mapper missing**, **load error** (header or size the loader rejects),
  **crash** (illegal opcode or another exception) and **timeout** (no picture
  within the cycle budget).

## Sources and licences

| Source | What | Licence | Committed |
|---|---|---|---|
| [christopherpow/nes-test-roms](https://github.com/christopherpow/nes-test-roms) | 263 test ROMs (blargg's CPU/PPU/APU/mapper tests and others, demos in `other/`) | No collection licence; the ROMs are distributed by their authors for emulator testing | No |
| [pinobatch/thwaite-nes](https://github.com/pinobatch/thwaite-nes) `thwaite.nes` | Game (NROM) | GPL-3.0 | No |
| [pinobatch/croom-nes](https://github.com/pinobatch/croom-nes) `croom.nes` | Game (NROM) | GPL-3.0 | No |
| [pinobatch/240p-test-mini](https://github.com/pinobatch/240p-test-mini) `240pee.nes` | Test suite (UNROM) | GPL-2.0 | No |
| [NovaSquirrel/NovaTheSquirrel](https://github.com/NovaSquirrel/NovaTheSquirrel) `nova.nes` | Game (MMC1) | GPL-3.0 | No |
| [pinobatch/zap-ruder](https://github.com/pinobatch/zap-ruder) `ruder.nes` | Zapper game (NROM) | See the repository (no SPDX id) | No |
| [pinobatch/allpads-nes](https://github.com/pinobatch/allpads-nes) `allpads.nes` | Controller test (NROM) | Zlib | No |
| [NovaSquirrel/DABG](https://github.com/NovaSquirrel/DABG) `dabg.nes` | Game (NROM) | Zlib | No |
| [pinobatch/pently](https://github.com/pinobatch/pently) `pently.nes`, `sfxed.nes` | Music engine demo, effect editor | Zlib | No |

Considered and left out: Tactus (no licence in the repository) and Super
Tilt Bro (WTFPL, but no ROM among the release assets). The GPL and Zlib ROMs
could be committed with their licence texts if a fixed corpus in git is ever
wanted; for now everything is fetched.

## Result (main at the time of writing)

299 ROMs: **109 pass**, 4 fail (blargg), **57 run**, 118 static, 10 black,
1 load error, **0 mapper missing, 0 crashes, 0 timeouts**.

| Mapper | Result |
|---|---|
| 0 NROM | 92 pass, 34 run, 95 static, 6 black |
| 1 MMC1 | 9 pass, 5 run, 5 static, 3 black |
| 2 UxROM | 3 run |
| 3 CNROM | 4 run, 5 static |
| 4 MMC3 | 8 pass, 4 fail, 4 run, 7 static, 1 black |
| 5 MMC5 | 3 run, 1 static |
| 7 AxROM | 1 static |
| 11 Color Dreams | 1 run, 3 static |
| 22 VRC2 | 1 run |
| 28 Action 53 | 1 run, 1 static |
| 34 BNROM | 1 run |
| ? | 1 load error |

All nine homebrew titles start and animate (allpads and sfxed wait on a
static screen for input, as expected).

## Top failures (for routing)

Core (agent3):

1. **CPU interrupt timing – fixed.** `cpu_interrupts_v2` 3-5 failed because
   the CPU saw the APU's IRQ in the same cycle the APU raised it; on the
   2A03 it reaches the CPU's IRQ input one cycle later. With that delay
   (mapper IRQs are not delayed) all five singles pass, together with
   `apu_test` 8/8 and `apu_reset` 6/6 (docs/cpu-reference-checks.md).
2. **MMC3 IRQ** – `mmc3_test` / `mmc3_test_2` 4-scanline_timing #12
   ("Scanline 239 IRQ should occur later when $2000=$10") is still open: a
   sub-dot timing question in the A12 reporting (docs/mappers.md). The
   6-MMC6 / 6-MMC3_alt failures are expected for a revision B MMC3 (each
   board revision fails one of them).
3. **Open bus and reset**: `ppu_open_bus` (agent4), `cpu_exec_space_apu`
   (controllers power on as if latched with no buttons, so an opcode fetch
   from `$4016` reads `$40`) and all `apu_reset` tests (`Apu2A03::reset()`
   on the reset button) pass.
4. **Black screens**: `dmc_tests/*` and `volume_tests/volumes.nes` are
   sound-only tests, so black is expected.

Investigated, not emulator bugs:

- `stars_se/StarsSE.NES`: the shipped binary (unlike the included source)
  calls the music init at `$8000`, which executes CLI; nothing ever reads
  `$4015` or writes `$4017` (a trace shows no access to `$4014-$4017`), so
  the frame IRQ that power-on enables (`$4017` = `$00`, confirmed by
  `apu_reset`) stays asserted and the bare-RTI handler re-enters forever
  (RTI restores I at once, so no instruction runs in between). It was
  probably made on emulators without a frame IRQ.
- `blargg_litewall-9/-10c` are interactive: the wall starts dark and lights
  up with the D-pad (`matnes-check frames --hold 30-250:right` shows it).
  The harness holds only Start, so they stay black.
- `other/high-hopes.nes` is a PAL demo with an iNES 1 header (no region).
  Its NMI runs a 208-line raster loop timed for PAL lines (106.5 CPU cycles);
  on NTSC the handler outlasts the frame, NMIs nest and the stack wraps, so
  the palette is never faded in. With `--region pal` it plays.

Cartridge loader: mapper 28 (Action 53), NROM-368 and AxROM with one
mirrored 16 KiB bank now load. `other/test28.nes` stops at test 2 ("This
mapper has a bus conflict"); neither a no-conflict nor an AND-with-ROM model
passes it, see [mappers](mappers.md); `other/LINUSMUS.NES`
is not an iNES file (expected).

Older blargg ROMs (2005) only show their result on screen, so the matrix
calls them "static"; they keep the result code at `$F8` (1 = passed, 2 or
more = the failing test). After 1200 pictures: `sprite_hit_tests` 1-11,
`vbl_nmi_timing` 1-7, `branch_timing_tests` 1-3, `sprite_overflow_tests`
1, 2, 4, 5 and `mmc3_irq_tests` 1-4 and 6 give 1. Open:
`sprite_overflow_tests/3.Timing` gives 5 (overflow flag timing, PPU), and
`pal_apu_tests/08.irq_timing` gives 2 when run with `--region pal` (the
harness runs them as NTSC, where 04-11 fail as expected).
`mmc3_irq_tests/5.MMC3_rev_A` gives 3, as expected for a revision B MMC3.

With `--sprite-limit off` (all sprites drawn) only `other/S0.NES`,
`other/SPRITE.NES` and `spritecans-2011` give different pictures, all of
them sprite-heavy by design; no draw-order artefacts were found.

No frontend issues were found headlessly; the web build runs the same core.

## Matrix

Notes give the blargg text, the error, or how many of the three pictures
differ.

| # | Mapper | ROM | Status | Notes |
|---|---|---|---|---|
| 0 | 0 | homebrew/allpads/allpads.nes | static | 2 distinct of 3 pictures |
| 1 | 0 | homebrew/croom/croom.nes | runs | 3 distinct of 3 pictures |
| 2 | 0 | homebrew/dabg/dabg.nes | runs | 3 distinct of 3 pictures |
| 3 | 0 | homebrew/pently/pently.nes | runs | 3 distinct of 3 pictures |
| 4 | 0 | homebrew/thwaite/thwaite.nes | runs | 3 distinct of 3 pictures |
| 5 | 0 | homebrew/zap-ruder/ruder.nes | runs | 3 distinct of 3 pictures |
| 6 | 0 | nes-test-roms/PaddleTest3/PaddleTest.nes | static | 1 distinct of 3 pictures |
| 7 | 0 | nes-test-roms/apu_mixer/dmc.nes | pass | PASS: Blargg status 0 cycles=21413685 resets=0 dmc channel mixing test 1. Should play short tone. 2. Should be nearly silent. 3. Should play short tone. Some cl |
| 8 | 0 | nes-test-roms/apu_mixer/noise.nes | pass | PASS: Blargg status 0 cycles=34517174 resets=0 noise channel mixing test 1. Should play short tone. 2. Should fade noise in, and out, without any tone. 3. Shoul |
| 9 | 0 | nes-test-roms/apu_mixer/square.nes | pass | PASS: Blargg status 0 cycles=28918412 resets=0 square channel mixing test 1. Should play short tone. 2. Should be nearly silent. 3. Should play short tone. Some |
| 10 | 0 | nes-test-roms/apu_mixer/triangle.nes | pass | PASS: Blargg status 0 cycles=18108027 resets=0 triangle channel mixing test 1. Should play short tone. 2. Should be nearly silent. 3. Should play short tone. So |
| 11 | 0 | nes-test-roms/apu_reset/4015_cleared.nes | pass | PASS: Blargg status 0 cycles=894837 resets=1 4015_cleared Passed |
| 12 | 0 | nes-test-roms/apu_reset/4017_timing.nes | pass | PASS: Blargg status 0 cycles=1371327 resets=1 Delay after effective $4017 write: 8 4017_timing Passed |
| 13 | 0 | nes-test-roms/apu_reset/4017_written.nes | pass | PASS: Blargg status 0 cycles=1639347 resets=2 4017_written Passed |
| 14 | 0 | nes-test-roms/apu_reset/irq_flag_cleared.nes | pass | PASS: Blargg status 0 cycles=924618 resets=1 irq_flag_cleared Passed |
| 15 | 0 | nes-test-roms/apu_reset/len_ctrs_enabled.nes | pass | PASS: Blargg status 0 cycles=1043740 resets=1 len_ctrs_enabled Passed |
| 16 | 0 | nes-test-roms/apu_reset/works_immediately.nes | pass | PASS: Blargg status 0 cycles=1073521 resets=1 works_immediately Passed |
| 17 | 0 | nes-test-roms/apu_test/rom_singles/1-len_ctr.nes | pass | PASS: Blargg status 0 cycles=626809 resets=0 1-len_ctr Passed |
| 18 | 0 | nes-test-roms/apu_test/rom_singles/2-len_table.nes | pass | PASS: Blargg status 0 cycles=448130 resets=0 2-len_table Passed |
| 19 | 0 | nes-test-roms/apu_test/rom_singles/3-irq_flag.nes | pass | PASS: Blargg status 0 cycles=597029 resets=0 3-irq_flag Passed |
| 20 | 0 | nes-test-roms/apu_test/rom_singles/4-jitter.nes | pass | PASS: Blargg status 0 cycles=567248 resets=0 4-jitter Passed |
| 21 | 0 | nes-test-roms/apu_test/rom_singles/5-len_timing.nes | pass | PASS: Blargg status 0 cycles=3366635 resets=0 5-len_timing Passed |
| 22 | 0 | nes-test-roms/apu_test/rom_singles/6-irq_flag_timing.nes | pass | PASS: Blargg status 0 cycles=626810 resets=0 6-irq_flag_timing Passed |
| 23 | 0 | nes-test-roms/apu_test/rom_singles/7-dmc_basics.nes | pass | PASS: Blargg status 0 cycles=716154 resets=0 7-dmc_basics Passed |
| 24 | 0 | nes-test-roms/apu_test/rom_singles/8-dmc_rates.nes | pass | PASS: Blargg status 0 cycles=865053 resets=0 8-dmc_rates Passed |
| 25 | 0 | nes-test-roms/blargg_apu_2005.07.30/01.len_ctr.nes | static | 1 distinct of 3 pictures |
| 26 | 0 | nes-test-roms/blargg_apu_2005.07.30/02.len_table.nes | static | 1 distinct of 3 pictures |
| 27 | 0 | nes-test-roms/blargg_apu_2005.07.30/03.irq_flag.nes | static | 1 distinct of 3 pictures |
| 28 | 0 | nes-test-roms/blargg_apu_2005.07.30/04.clock_jitter.nes | static | 1 distinct of 3 pictures |
| 29 | 0 | nes-test-roms/blargg_apu_2005.07.30/05.len_timing_mode0.nes | static | 1 distinct of 3 pictures |
| 30 | 0 | nes-test-roms/blargg_apu_2005.07.30/06.len_timing_mode1.nes | static | 1 distinct of 3 pictures |
| 31 | 0 | nes-test-roms/blargg_apu_2005.07.30/07.irq_flag_timing.nes | static | 1 distinct of 3 pictures |
| 32 | 0 | nes-test-roms/blargg_apu_2005.07.30/08.irq_timing.nes | static | 1 distinct of 3 pictures |
| 33 | 0 | nes-test-roms/blargg_apu_2005.07.30/09.reset_timing.nes | static | 1 distinct of 3 pictures |
| 34 | 0 | nes-test-roms/blargg_apu_2005.07.30/10.len_halt_timing.nes | static | 1 distinct of 3 pictures |
| 35 | 0 | nes-test-roms/blargg_apu_2005.07.30/11.len_reload_timing.nes | static | 1 distinct of 3 pictures |
| 36 | 0 | nes-test-roms/blargg_litewall/litewall2.nes | runs | 3 distinct of 3 pictures |
| 37 | 0 | nes-test-roms/blargg_litewall/litewall3.nes | runs | 3 distinct of 3 pictures |
| 38 | 0 | nes-test-roms/blargg_litewall/litewall5.nes | runs | 3 distinct of 3 pictures |
| 39 | 0 | nes-test-roms/blargg_ppu_tests_2005.09.15b/palette_ram.nes | static | 1 distinct of 3 pictures |
| 40 | 0 | nes-test-roms/blargg_ppu_tests_2005.09.15b/power_up_palette.nes | static | 1 distinct of 3 pictures |
| 41 | 0 | nes-test-roms/blargg_ppu_tests_2005.09.15b/sprite_ram.nes | static | 1 distinct of 3 pictures |
| 42 | 0 | nes-test-roms/blargg_ppu_tests_2005.09.15b/vbl_clear_time.nes | static | 1 distinct of 3 pictures |
| 43 | 0 | nes-test-roms/blargg_ppu_tests_2005.09.15b/vram_access.nes | static | 1 distinct of 3 pictures |
| 44 | 0 | nes-test-roms/branch_timing_tests/1.Branch_Basics.nes | static | 1 distinct of 3 pictures |
| 45 | 0 | nes-test-roms/branch_timing_tests/2.Backward_Branch.nes | static | 1 distinct of 3 pictures |
| 46 | 0 | nes-test-roms/branch_timing_tests/3.Forward_Branch.nes | static | 1 distinct of 3 pictures |
| 47 | 0 | nes-test-roms/cpu_dummy_writes/cpu_dummy_writes_oam.nes | pass | PASS: Blargg status 0 cycles=9885058 resets=0 [0;37mTEST: cpu_dummy_writes_oam [0;33mThis program verifies that the CPU does 2x writes properly. Any read-modi |
| 48 | 0 | nes-test-roms/cpu_dummy_writes/cpu_dummy_writes_ppumem.nes | pass | PASS: Blargg status 0 cycles=7055892 resets=0 [0;37mTEST: cpu_dummy_writes_ppumem [0;33mThis program verifies that the CPU does 2x writes properly. Any read-m |
| 49 | 0 | nes-test-roms/cpu_exec_space/test_cpu_exec_space_apu.nes | pass | PASS: Blargg status 0 cycles=8991627 resets=0 [0;37mTEST: test_cpu_exec_space_apu [0;33mThis program verifies that the CPU can execute code from any possible  |
| 50 | 0 | nes-test-roms/cpu_exec_space/test_cpu_exec_space_ppuio.nes | pass | PASS: Blargg status 0 cycles=1367817 resets=0 [0;37mTEST:test_cpu_exec_space_ppuio [0;33mThis program verifies that the CPU can execute code from any possible |
| 51 | 0 | nes-test-roms/cpu_interrupts_v2/rom_singles/1-cli_latency.nes | pass | PASS: Blargg status 0 cycles=477905 resets=0 1-cli_latency Passed |
| 52 | 0 | nes-test-roms/cpu_interrupts_v2/rom_singles/2-nmi_and_brk.nes | pass | PASS: Blargg status 0 cycles=3217732 resets=0 NMI BRK 00 27  36  00  26  36  00  26  36  00  36  00  00  36  00  00  36  00  00  36  00  00  36  00  00  27  36  |
| 53 | 0 | nes-test-roms/cpu_interrupts_v2/rom_singles/3-nmi_and_irq.nes | pass | PASS: Blargg status 0 cycles=3813340 resets=0 NMI BRK 23  00  21  00  21  00  20  00  20  00  20  00  20  00  20  00  20  00  20  00  25  20  25  20  3-nmi_and_ |
| 54 | 0 | nes-test-roms/cpu_interrupts_v2/rom_singles/4-irq_and_dma.nes | pass | PASS: Blargg status 0 cycles=2086057 resets=0 0 +0 1 +1 1 +2 2 +3 2 +4 4 +5 4 +6 7 +7 7 +8 7 +9 7 +10 8 +11 8 +12 8 +13 ... 8 +524 8 +525 8 +526 9 +527 4-irq_an |
| 55 | 0 | nes-test-roms/cpu_interrupts_v2/rom_singles/5-branch_delays_irq.nes | pass | PASS: Blargg status 0 cycles=11496693 resets=0 test_jmp T+ CK PC 00 02 04  01 01 04  02 03 07  03 02 07  04 01 07  05 02 08  06 01 08  07 03 08  08 02 08  09 01 |
| 56 | 0 | nes-test-roms/cpu_reset/ram_after_reset.nes | pass | PASS: Blargg status 0 cycles=4464976 resets=1 ram_after_reset Passed |
| 57 | 0 | nes-test-roms/cpu_reset/registers.nes | pass | PASS: Blargg status 0 cycles=4673441 resets=1 A  X  Y  P  S 34 56 78 FF 0F  registers Passed |
| 58 | 0 | nes-test-roms/cpu_timing_test6/cpu_timing_test.nes | runs | 2 distinct of 3 pictures |
| 59 | 0 | nes-test-roms/dmc_dma_during_read4/dma_2007_read.nes | static | 1 distinct of 3 pictures |
| 60 | 0 | nes-test-roms/dmc_dma_during_read4/dma_2007_write.nes | static | 1 distinct of 3 pictures |
| 61 | 0 | nes-test-roms/dmc_dma_during_read4/dma_4016_read.nes | static | 1 distinct of 3 pictures |
| 62 | 0 | nes-test-roms/dmc_dma_during_read4/double_2007_read.nes | static | 1 distinct of 3 pictures |
| 63 | 0 | nes-test-roms/dmc_dma_during_read4/read_write_2007.nes | static | 1 distinct of 3 pictures |
| 64 | 0 | nes-test-roms/dmc_tests/buffer_retained.nes | black | 1 distinct of 3 pictures |
| 65 | 0 | nes-test-roms/dmc_tests/latency.nes | black | 1 distinct of 3 pictures |
| 66 | 0 | nes-test-roms/dmc_tests/status.nes | black | 1 distinct of 3 pictures |
| 67 | 0 | nes-test-roms/dmc_tests/status_irq.nes | black | 1 distinct of 3 pictures |
| 68 | 0 | nes-test-roms/dpcmletterbox/dpcmletterbox.nes | static | 1 distinct of 3 pictures |
| 69 | 0 | nes-test-roms/full_palette/flowing_palette.nes | runs | 2 distinct of 3 pictures |
| 70 | 0 | nes-test-roms/full_palette/full_palette.nes | static | 1 distinct of 3 pictures |
| 71 | 0 | nes-test-roms/full_palette/full_palette_smooth.nes | static | 1 distinct of 3 pictures |
| 72 | 0 | nes-test-roms/instr_misc/rom_singles/01-abs_x_wrap.nes | pass | PASS: Blargg status 0 cycles=355274 resets=0 01-abs_x_wrap Passed |
| 73 | 0 | nes-test-roms/instr_misc/rom_singles/02-branch_wrap.nes | pass | PASS: Blargg status 0 cycles=325489 resets=0 02-branch_wrap Passed |
| 74 | 0 | nes-test-roms/instr_misc/rom_singles/03-dummy_reads.nes | pass | PASS: Blargg status 0 cycles=1665623 resets=0 03-dummy_reads Passed |
| 75 | 0 | nes-test-roms/instr_misc/rom_singles/04-dummy_reads_apu.nes | pass | PASS: Blargg status 0 cycles=4167195 resets=0 04-dummy_reads_apu Passed |
| 76 | 0 | nes-test-roms/instr_test-v3/rom_singles/01-implied.nes | pass | PASS: Blargg status 0 cycles=2886643 resets=0 01-implied Passed |
| 77 | 0 | nes-test-roms/instr_test-v3/rom_singles/02-immediate.nes | pass | PASS: Blargg status 0 cycles=2588839 resets=0 02-immediate Passed |
| 78 | 0 | nes-test-roms/instr_test-v3/rom_singles/03-zero_page.nes | pass | PASS: Blargg status 0 cycles=3452475 resets=0 03-zero_page Passed |
| 79 | 0 | nes-test-roms/instr_test-v3/rom_singles/04-zp_xy.nes | pass | PASS: Blargg status 0 cycles=7740894 resets=0 04-zp_xy Passed |
| 80 | 0 | nes-test-roms/instr_test-v3/rom_singles/05-absolute.nes | pass | PASS: Blargg status 0 cycles=3273796 resets=0 05-absolute Passed |
| 81 | 0 | nes-test-roms/instr_test-v3/rom_singles/06-abs_xy.nes | pass | PASS: Blargg status 0 cycles=10897644 resets=0 06-abs_xy Passed |
| 82 | 0 | nes-test-roms/instr_test-v3/rom_singles/07-ind_x.nes | pass | PASS: Blargg status 0 cycles=4345897 resets=0 07-ind_x Passed |
| 83 | 0 | nes-test-roms/instr_test-v3/rom_singles/08-ind_y.nes | pass | PASS: Blargg status 0 cycles=4107652 resets=0 08-ind_y Passed |
| 84 | 0 | nes-test-roms/instr_test-v3/rom_singles/09-branches.nes | pass | PASS: Blargg status 0 cycles=1218924 resets=0 09-branches Passed |
| 85 | 0 | nes-test-roms/instr_test-v3/rom_singles/10-stack.nes | pass | PASS: Blargg status 0 cycles=4881947 resets=0 10-stack Passed |
| 86 | 0 | nes-test-roms/instr_test-v3/rom_singles/11-jmp_jsr.nes | pass | PASS: Blargg status 0 cycles=504191 resets=0 11-jmp_jsr Passed |
| 87 | 0 | nes-test-roms/instr_test-v3/rom_singles/12-rts.nes | pass | PASS: Blargg status 0 cycles=414846 resets=0 12-rts Passed |
| 88 | 0 | nes-test-roms/instr_test-v3/rom_singles/13-rti.nes | pass | PASS: Blargg status 0 cycles=474411 resets=0 13-rti Passed |
| 89 | 0 | nes-test-roms/instr_test-v3/rom_singles/14-brk.nes | pass | PASS: Blargg status 0 cycles=772218 resets=0 14-brk Passed |
| 90 | 0 | nes-test-roms/instr_test-v3/rom_singles/15-special.nes | pass | PASS: Blargg status 0 cycles=448129 resets=0 15-special Passed |
| 91 | 0 | nes-test-roms/instr_test-v5/rom_singles/01-basics.nes | pass | PASS: Blargg status 0 cycles=567252 resets=0 01-basics Passed |
| 92 | 0 | nes-test-roms/instr_test-v5/rom_singles/02-implied.nes | pass | PASS: Blargg status 0 cycles=2916437 resets=0 02-implied Passed |
| 93 | 0 | nes-test-roms/instr_test-v5/rom_singles/03-immediate.nes | pass | PASS: Blargg status 0 cycles=2618628 resets=0 03-immediate Passed |
| 94 | 0 | nes-test-roms/instr_test-v5/rom_singles/04-zero_page.nes | pass | PASS: Blargg status 0 cycles=3512049 resets=0 04-zero_page Passed |
| 95 | 0 | nes-test-roms/instr_test-v5/rom_singles/05-zp_xy.nes | pass | PASS: Blargg status 0 cycles=7800466 resets=0 05-zp_xy Passed |
| 96 | 0 | nes-test-roms/instr_test-v5/rom_singles/06-absolute.nes | pass | PASS: Blargg status 0 cycles=3303582 resets=0 06-absolute Passed |
| 97 | 0 | nes-test-roms/instr_test-v5/rom_singles/07-abs_xy.nes | pass | PASS: Blargg status 0 cycles=10927435 resets=0 07-abs_xy Passed |
| 98 | 0 | nes-test-roms/instr_test-v5/rom_singles/08-ind_x.nes | pass | PASS: Blargg status 0 cycles=4375691 resets=0 08-ind_x Passed |
| 99 | 0 | nes-test-roms/instr_test-v5/rom_singles/09-ind_y.nes | pass | PASS: Blargg status 0 cycles=4107662 resets=0 09-ind_y Passed |
| 100 | 0 | nes-test-roms/instr_test-v5/rom_singles/10-branches.nes | pass | PASS: Blargg status 0 cycles=1248718 resets=0 10-branches Passed |
| 101 | 0 | nes-test-roms/instr_test-v5/rom_singles/11-stack.nes | pass | PASS: Blargg status 0 cycles=4911740 resets=0 11-stack Passed |
| 102 | 0 | nes-test-roms/instr_test-v5/rom_singles/12-jmp_jsr.nes | pass | PASS: Blargg status 0 cycles=533981 resets=0 12-jmp_jsr Passed |
| 103 | 0 | nes-test-roms/instr_test-v5/rom_singles/13-rts.nes | pass | PASS: Blargg status 0 cycles=474421 resets=0 13-rts Passed |
| 104 | 0 | nes-test-roms/instr_test-v5/rom_singles/14-rti.nes | pass | PASS: Blargg status 0 cycles=444641 resets=0 14-rti Passed |
| 105 | 0 | nes-test-roms/instr_test-v5/rom_singles/15-brk.nes | pass | PASS: Blargg status 0 cycles=772225 resets=0 15-brk Passed |
| 106 | 0 | nes-test-roms/instr_test-v5/rom_singles/16-special.nes | pass | PASS: Blargg status 0 cycles=448129 resets=0 16-special Passed |
| 107 | 0 | nes-test-roms/instr_timing/rom_singles/1-instr_timing.nes | pass | PASS: Blargg status 0 cycles=30135766 resets=0 Instruction timing test Takes about 25 seconds. Doesn't time the 8 branches and 12 illegal instructions. Official |
| 108 | 0 | nes-test-roms/instr_timing/rom_singles/2-branch_timing.nes | pass | PASS: Blargg status 0 cycles=4167192 resets=0 2-branch_timing Passed |
| 109 | 0 | nes-test-roms/nes15-1.0.0/nes15-NTSC.nes | static | 2 distinct of 3 pictures |
| 110 | 0 | nes-test-roms/nes15-1.0.0/nes15-PAL.nes | static | 2 distinct of 3 pictures |
| 111 | 0 | nes-test-roms/nes_instr_test/rom_singles/01-implied.nes | pass | PASS: Blargg status 0 cycles=1874076 resets=0 01-implied Passed |
| 112 | 0 | nes-test-roms/nes_instr_test/rom_singles/02-immediate.nes | pass | PASS: Blargg status 0 cycles=1695393 resets=0 02-immediate Passed |
| 113 | 0 | nes-test-roms/nes_instr_test/rom_singles/03-zero_page.nes | pass | PASS: Blargg status 0 cycles=2231447 resets=0 03-zero_page Passed |
| 114 | 0 | nes-test-roms/nes_instr_test/rom_singles/04-zp_xy.nes | pass | PASS: Blargg status 0 cycles=5179732 resets=0 04-zp_xy Passed |
| 115 | 0 | nes-test-roms/nes_instr_test/rom_singles/05-absolute.nes | pass | PASS: Blargg status 0 cycles=2112324 resets=0 05-absolute Passed |
| 116 | 0 | nes-test-roms/nes_instr_test/rom_singles/06-abs_xy.nes | pass | PASS: Blargg status 0 cycles=7234597 resets=0 06-abs_xy Passed |
| 117 | 0 | nes-test-roms/nes_instr_test/rom_singles/07-ind_x.nes | pass | PASS: Blargg status 0 cycles=3095083 resets=0 07-ind_x Passed |
| 118 | 0 | nes-test-roms/nes_instr_test/rom_singles/08-ind_y.nes | pass | PASS: Blargg status 0 cycles=2916398 resets=0 08-ind_y Passed |
| 119 | 0 | nes-test-roms/nes_instr_test/rom_singles/09-branches.nes | pass | PASS: Blargg status 0 cycles=980658 resets=0 09-branches Passed |
| 120 | 0 | nes-test-roms/nes_instr_test/rom_singles/10-stack.nes | pass | PASS: Blargg status 0 cycles=3809818 resets=0 10-stack Passed |
| 121 | 0 | nes-test-roms/nes_instr_test/rom_singles/11-special.nes | pass | PASS: Blargg status 0 cycles=295699 resets=0 11-special Passed |
| 122 | 0 | nes-test-roms/nmi_sync/demo_ntsc.nes | static | 1 distinct of 3 pictures |
| 123 | 0 | nes-test-roms/nmi_sync/demo_pal.nes | static | 1 distinct of 3 pictures |
| 124 | 0 | nes-test-roms/nrom368/fail368.nes | static | 1 distinct of 3 pictures |
| 125 | 0 | nes-test-roms/nrom368/test1.nes | static | 1 distinct of 3 pictures |
| 126 | 0 | nes-test-roms/ny2011/ny2011.nes | runs | 3 distinct of 3 pictures |
| 127 | 0 | nes-test-roms/oam_read/oam_read.nes | pass | PASS: Blargg status 0 cycles=831753 resets=0 ---------------- ---------------- ---------------- ---------------- ---------------- ---------------- ------------- |
| 128 | 0 | nes-test-roms/oam_stress/oam_stress.nes | pass | PASS: Blargg status 0 cycles=50773931 resets=0 ---------------- ---------------- ---------------- ---------------- ---------------- ---------------- ----------- |
| 129 | 0 | nes-test-roms/other/2003-test.nes | static | 1 distinct of 3 pictures |
| 130 | 0 | nes-test-roms/other/BLOCKS.NES | runs | 3 distinct of 3 pictures |
| 131 | 0 | nes-test-roms/other/Duelito.nes | runs | 2 distinct of 3 pictures |
| 132 | 0 | nes-test-roms/other/FLAME.NES | runs | 3 distinct of 3 pictures |
| 133 | 0 | nes-test-roms/other/GENIE.NES | runs | 3 distinct of 3 pictures |
| 134 | 0 | nes-test-roms/other/GREYS.NES | static | 1 distinct of 3 pictures |
| 135 | 0 | nes-test-roms/other/MOTION.NES | runs | 3 distinct of 3 pictures |
| 136 | 0 | nes-test-roms/other/RasterChromaLuma.NES | runs | 3 distinct of 3 pictures |
| 137 | 0 | nes-test-roms/other/RasterDemo.NES | runs | 3 distinct of 3 pictures |
| 138 | 0 | nes-test-roms/other/RasterTest1.NES | runs | 3 distinct of 3 pictures |
| 139 | 0 | nes-test-roms/other/RasterTest2.NES | static | 1 distinct of 3 pictures |
| 140 | 0 | nes-test-roms/other/RasterTest3.NES | static | 1 distinct of 3 pictures |
| 141 | 0 | nes-test-roms/other/RasterTest3a.NES | static | 1 distinct of 3 pictures |
| 142 | 0 | nes-test-roms/other/RasterTest3b.NES | static | 1 distinct of 3 pictures |
| 143 | 0 | nes-test-roms/other/RasterTest3c.NES | static | 1 distinct of 3 pictures |
| 144 | 0 | nes-test-roms/other/RasterTest3d.NES | static | 1 distinct of 3 pictures |
| 145 | 0 | nes-test-roms/other/RasterTest3e.NES | static | 1 distinct of 3 pictures |
| 146 | 0 | nes-test-roms/other/S0.NES | static | 1 distinct of 3 pictures |
| 147 | 0 | nes-test-roms/other/SPRITE.NES | runs | 3 distinct of 3 pictures |
| 148 | 0 | nes-test-roms/other/Sayoonara!.NES | runs | 3 distinct of 3 pictures |
| 149 | 0 | nes-test-roms/other/SimpleParallaxDemo.nes | static | 1 distinct of 3 pictures |
| 150 | 0 | nes-test-roms/other/TEST.NES | runs | 2 distinct of 3 pictures |
| 151 | 0 | nes-test-roms/other/apocalypse.nes | runs | 3 distinct of 3 pictures |
| 152 | 0 | nes-test-roms/other/blargg_litewall-2.nes | runs | 3 distinct of 3 pictures |
| 153 | 0 | nes-test-roms/other/demo jitter.nes | static | 1 distinct of 3 pictures |
| 154 | 0 | nes-test-roms/other/demo.nes | static | 1 distinct of 3 pictures |
| 155 | 0 | nes-test-roms/other/logo (E).nes | static | 2 distinct of 3 pictures |
| 156 | 0 | nes-test-roms/other/manhole.nes | runs | 3 distinct of 3 pictures |
| 157 | 0 | nes-test-roms/other/minipack.nes | runs | 3 distinct of 3 pictures |
| 158 | 0 | nes-test-roms/other/nescafe.nes | runs | 3 distinct of 3 pictures |
| 159 | 0 | nes-test-roms/other/nestest.nes | static | 2 distinct of 3 pictures |
| 160 | 0 | nes-test-roms/other/new-game.nes | static | 1 distinct of 3 pictures |
| 161 | 0 | nes-test-roms/other/oc.nes | runs | 3 distinct of 3 pictures |
| 162 | 0 | nes-test-roms/other/physics.0.1.nes | runs | 3 distinct of 3 pictures |
| 163 | 0 | nes-test-roms/other/read2004.nes | static | 1 distinct of 3 pictures |
| 164 | 0 | nes-test-roms/other/snow.nes | runs | 3 distinct of 3 pictures |
| 165 | 0 | nes-test-roms/other/window2_ntsc.nes | static | 1 distinct of 3 pictures |
| 166 | 0 | nes-test-roms/other/window2_pal.nes | static | 1 distinct of 3 pictures |
| 167 | 0 | nes-test-roms/other/window_old_ntsc.nes | static | 1 distinct of 3 pictures |
| 168 | 0 | nes-test-roms/other/window_old_pal.nes | static | 1 distinct of 3 pictures |
| 169 | 0 | nes-test-roms/pal_apu_tests/01.len_ctr.nes | static | 1 distinct of 3 pictures |
| 170 | 0 | nes-test-roms/pal_apu_tests/02.len_table.nes | static | 1 distinct of 3 pictures |
| 171 | 0 | nes-test-roms/pal_apu_tests/03.irq_flag.nes | static | 1 distinct of 3 pictures |
| 172 | 0 | nes-test-roms/pal_apu_tests/04.clock_jitter.nes | static | 1 distinct of 3 pictures |
| 173 | 0 | nes-test-roms/pal_apu_tests/05.len_timing_mode0.nes | static | 1 distinct of 3 pictures |
| 174 | 0 | nes-test-roms/pal_apu_tests/06.len_timing_mode1.nes | static | 1 distinct of 3 pictures |
| 175 | 0 | nes-test-roms/pal_apu_tests/07.irq_flag_timing.nes | static | 1 distinct of 3 pictures |
| 176 | 0 | nes-test-roms/pal_apu_tests/08.irq_timing.nes | static | 1 distinct of 3 pictures |
| 177 | 0 | nes-test-roms/pal_apu_tests/10.len_halt_timing.nes | static | 1 distinct of 3 pictures |
| 178 | 0 | nes-test-roms/pal_apu_tests/11.len_reload_timing.nes | static | 1 distinct of 3 pictures |
| 179 | 0 | nes-test-roms/ppu_open_bus/ppu_open_bus.nes | pass | PASS: Blargg status 0 cycles=7472845 resets=0 ppu_open_bus Passed |
| 180 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/01-vbl_basics.nes | pass | PASS: Blargg status 0 cycles=4230269 resets=0 01-vbl_basics Passed |
| 181 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/02-vbl_set_time.nes | pass | PASS: Blargg status 0 cycles=5332158 resets=0 T+ 1 2 00 - V 01 - V 02 - V 03 - V 04 - - 05 V - 06 V - 07 V - 08 V - 02-vbl_set_time Passed |
| 182 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/03-vbl_clear_time.nes | pass | PASS: Blargg status 0 cycles=5064128 resets=0 00 V 01 V 02 V 03 V 04 V 05 V 06 - 07 - 08 - 03-vbl_clear_time Passed |
| 183 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/04-nmi_control.nes | pass | PASS: Blargg status 0 cycles=1043739 resets=0 04-nmi_control Passed |
| 184 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/05-nmi_timing.nes | pass | PASS: Blargg status 0 cycles=6553166 resets=0 00 4 01 4 02 4 03 3 04 3 05 3 06 3 07 3 08 3 09 2 05-nmi_timing Passed |
| 185 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/06-suppression.nes | pass | PASS: Blargg status 0 cycles=6642506 resets=0 00 - N 01 - N 02 - N 03 - N 04 - - 05 V - 06 V - 07 V N 08 V N 09 V N 06-suppression Passed |
| 186 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/07-nmi_on_timing.nes | pass | PASS: Blargg status 0 cycles=5897988 resets=0 00 N 01 N 02 N 03 N 04 N 05 - 06 - 07 - 08 - 07-nmi_on_timing Passed |
| 187 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/08-nmi_off_timing.nes | pass | PASS: Blargg status 0 cycles=6612724 resets=0 03 - 04 - 05 - 06 - 07 N 08 N 09 N 0A N 0B N 0C N 08-nmi_off_timing Passed |
| 188 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/09-even_odd_frames.nes | pass | PASS: Blargg status 0 cycles=2086064 resets=0 00 01 01 02  09-even_odd_frames Passed |
| 189 | 0 | nes-test-roms/ppu_vbl_nmi/rom_singles/10-even_odd_timing.nes | pass | PASS: Blargg status 0 cycles=4260049 resets=0 08 08 09 07  10-even_odd_timing Passed |
| 190 | 0 | nes-test-roms/scanline-a1/scanline.nes | static | 1 distinct of 3 pictures |
| 191 | 0 | nes-test-roms/scanline/scanline.nes | static | 1 distinct of 3 pictures |
| 192 | 0 | nes-test-roms/soundtest/SNDTEST.NES | static | 1 distinct of 3 pictures |
| 193 | 0 | nes-test-roms/sprdma_and_dmc_dma/sprdma_and_dmc_dma.nes | pass | PASS: Blargg status 0 cycles=4140931 resets=0 T+ Clocks (decimal) 00 527 01 528 02 527 03 528 04 527 05 526 06 525 07 526 08 525 09 526 0A 525 0B 526 0C 525 0D  |
| 194 | 0 | nes-test-roms/sprdma_and_dmc_dma/sprdma_and_dmc_dma_512.nes | pass | PASS: Blargg status 0 cycles=4170711 resets=0 T+ Clocks (decimal) 00 525 01 526 02 525 03 526 04 524 05 525 06 526 07 527 08 527 09 528 0A 526 0B 527 0C 527 0D  |
| 195 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/01.basics.nes | static | 1 distinct of 3 pictures |
| 196 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/02.alignment.nes | static | 1 distinct of 3 pictures |
| 197 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/03.corners.nes | static | 1 distinct of 3 pictures |
| 198 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/04.flip.nes | static | 1 distinct of 3 pictures |
| 199 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/05.left_clip.nes | static | 1 distinct of 3 pictures |
| 200 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/06.right_edge.nes | static | 1 distinct of 3 pictures |
| 201 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/07.screen_bottom.nes | static | 1 distinct of 3 pictures |
| 202 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/08.double_height.nes | static | 1 distinct of 3 pictures |
| 203 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/09.timing_basics.nes | static | 2 distinct of 3 pictures |
| 204 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/10.timing_order.nes | static | 1 distinct of 3 pictures |
| 205 | 0 | nes-test-roms/sprite_hit_tests_2005.10.05/11.edge_timing.nes | static | 2 distinct of 3 pictures |
| 206 | 0 | nes-test-roms/sprite_overflow_tests/1.Basics.nes | static | 1 distinct of 3 pictures |
| 207 | 0 | nes-test-roms/sprite_overflow_tests/2.Details.nes | static | 1 distinct of 3 pictures |
| 208 | 0 | nes-test-roms/sprite_overflow_tests/3.Timing.nes | static | 1 distinct of 3 pictures |
| 209 | 0 | nes-test-roms/sprite_overflow_tests/4.Obscure.nes | static | 1 distinct of 3 pictures |
| 210 | 0 | nes-test-roms/sprite_overflow_tests/5.Emulator.nes | static | 1 distinct of 3 pictures |
| 211 | 0 | nes-test-roms/spritecans-2011/spritecans.nes | runs | 3 distinct of 3 pictures |
| 212 | 0 | nes-test-roms/stars_se/StarsSE.NES | black | 1 distinct of 3 pictures |
| 213 | 0 | nes-test-roms/stress/NEStress.NES | runs | 3 distinct of 3 pictures |
| 214 | 0 | nes-test-roms/tutor/tutor.nes | runs | 3 distinct of 3 pictures |
| 215 | 0 | nes-test-roms/tvpassfail/tv.nes | runs | 3 distinct of 3 pictures |
| 216 | 0 | nes-test-roms/vaus-test/vaus-test.nes | static | 1 distinct of 3 pictures |
| 217 | 0 | nes-test-roms/vbl_nmi_timing/1.frame_basics.nes | static | 2 distinct of 3 pictures |
| 218 | 0 | nes-test-roms/vbl_nmi_timing/2.vbl_timing.nes | static | 2 distinct of 3 pictures |
| 219 | 0 | nes-test-roms/vbl_nmi_timing/3.even_odd_frames.nes | static | 2 distinct of 3 pictures |
| 220 | 0 | nes-test-roms/vbl_nmi_timing/4.vbl_clear_timing.nes | static | 2 distinct of 3 pictures |
| 221 | 0 | nes-test-roms/vbl_nmi_timing/5.nmi_suppression.nes | static | 2 distinct of 3 pictures |
| 222 | 0 | nes-test-roms/vbl_nmi_timing/6.nmi_disable.nes | static | 2 distinct of 3 pictures |
| 223 | 0 | nes-test-roms/vbl_nmi_timing/7.nmi_timing.nes | static | 2 distinct of 3 pictures |
| 224 | 0 | nes-test-roms/volume_tests/volumes.nes | black | 1 distinct of 3 pictures |
| 225 | 0 | nes-test-roms/window5/colorwin_ntsc.nes | static | 1 distinct of 3 pictures |
| 226 | 0 | nes-test-roms/window5/colorwin_pal.nes | static | 1 distinct of 3 pictures |
| 227 | 1 | homebrew/nova/nova.nes | runs | 3 distinct of 3 pictures |
| 228 | 1 | homebrew/pently/sfxed.nes | static | 1 distinct of 3 pictures |
| 229 | 1 | nes-test-roms/MMC1_A12/mmc1_a12.nes | static | 1 distinct of 3 pictures |
| 230 | 1 | nes-test-roms/apu_test/apu_test.nes | pass | PASS: Blargg status 0 cycles=8842713 resets=0 8-dmc_rates Passed All 8 tests passed |
| 231 | 1 | nes-test-roms/blargg_litewall/blargg_litewall-10c.nes | black | 1 distinct of 3 pictures |
| 232 | 1 | nes-test-roms/blargg_litewall/blargg_litewall-9.nes | black | 1 distinct of 3 pictures |
| 233 | 1 | nes-test-roms/blargg_nes_cpu_test5/cpu.nes | runs | 3 distinct of 3 pictures |
| 234 | 1 | nes-test-roms/blargg_nes_cpu_test5/official.nes | runs | 3 distinct of 3 pictures |
| 235 | 1 | nes-test-roms/cpu_interrupts_v2/cpu_interrupts.nes | pass | PASS: Blargg status 0 cycles=21767458 resets=0 test_jmp T+ CK PC 00 02 04  01 01 04  02 03 07  03 02 07  04 01 07  05 02 08  06 01 08  07 03 08  08 02 08  09 01 |
| 236 | 1 | nes-test-roms/instr_misc/instr_misc.nes | pass | PASS: Blargg status 0 cycles=6698508 resets=0 04-dummy_reads_apu Passed All 4 tests passed |
| 237 | 1 | nes-test-roms/instr_test-v3/all_instrs.nes | pass | PASS: Blargg status 0 cycles=69624971 resets=0 All 15 tests passed |
| 238 | 1 | nes-test-roms/instr_test-v3/official_only.nes | pass | PASS: Blargg status 0 cycles=53692318 resets=0 All 15 tests passed |
| 239 | 1 | nes-test-roms/instr_test-v5/all_instrs.nes | pass | PASS: Blargg status 0 cycles=71411801 resets=0 All 16 tests passed |
| 240 | 1 | nes-test-roms/instr_test-v5/official_only.nes | pass | PASS: Blargg status 0 cycles=55598270 resets=0 All 16 tests passed |
| 241 | 1 | nes-test-roms/instr_timing/instr_timing.nes | pass | PASS: Blargg status 0 cycles=38712562 resets=0 2-branch_timing Passed All 2 tests passed |
| 242 | 1 | nes-test-roms/other/8bitpeoples_-_deadline_console_invitro.nes | runs | 3 distinct of 3 pictures |
| 243 | 1 | nes-test-roms/other/Retrocoders - Years behind.NES | static | 1 distinct of 3 pictures |
| 244 | 1 | nes-test-roms/other/blargg_litewall-9.nes | black | 1 distinct of 3 pictures |
| 245 | 1 | nes-test-roms/other/midscanline.nes | static | 1 distinct of 3 pictures |
| 246 | 1 | nes-test-roms/other/pulsar.nes | runs | 3 distinct of 3 pictures |
| 247 | 1 | nes-test-roms/ppu_vbl_nmi/ppu_vbl_nmi.nes | pass | PASS: Blargg status 0 cycles=47944732 resets=0 08 08 09 07  10-even_odd_timing Passed All 10 tests passed |
| 248 | 1 | nes-test-roms/scrolltest/scroll.nes | static | 1 distinct of 3 pictures |
| 249 | 2 | homebrew/240p-test-mini/240pee.nes | runs | 3 distinct of 3 pictures |
| 250 | 2 | nes-test-roms/240pee/240pee.nes | runs | 3 distinct of 3 pictures |
| 251 | 2 | nes-test-roms/other/PCM.demo.wgraphics.nes | runs | 3 distinct of 3 pictures |
| 252 | 3 | nes-test-roms/cpu_dummy_reads/cpu_dummy_reads.nes | static | 1 distinct of 3 pictures |
| 253 | 3 | nes-test-roms/other/CMC80s.NES | runs | 3 distinct of 3 pictures |
| 254 | 3 | nes-test-roms/other/TANESPOT.NES | runs | 3 distinct of 3 pictures |
| 255 | 3 | nes-test-roms/other/quantum_disco_brothers_by_wAMMA.nes | runs | 3 distinct of 3 pictures |
| 256 | 3 | nes-test-roms/ppu_read_buffer/test_ppu_read_buffer.nes | runs | 3 distinct of 3 pictures |
| 257 | 3 | nes-test-roms/read_joy3/count_errors.nes | static | 1 distinct of 3 pictures |
| 258 | 3 | nes-test-roms/read_joy3/count_errors_fast.nes | static | 1 distinct of 3 pictures |
| 259 | 3 | nes-test-roms/read_joy3/test_buttons.nes | static | 2 distinct of 3 pictures |
| 260 | 3 | nes-test-roms/read_joy3/thorough_test.nes | static | 2 distinct of 3 pictures |
| 261 | 4 | nes-test-roms/mmc3_irq_tests/1.Clocking.nes | static | 1 distinct of 3 pictures |
| 262 | 4 | nes-test-roms/mmc3_irq_tests/2.Details.nes | static | 1 distinct of 3 pictures |
| 263 | 4 | nes-test-roms/mmc3_irq_tests/3.A12_clocking.nes | static | 1 distinct of 3 pictures |
| 264 | 4 | nes-test-roms/mmc3_irq_tests/4.Scanline_timing.nes | static | 2 distinct of 3 pictures |
| 265 | 4 | nes-test-roms/mmc3_irq_tests/5.MMC3_rev_A.nes | static | 1 distinct of 3 pictures |
| 266 | 4 | nes-test-roms/mmc3_irq_tests/6.MMC3_rev_B.nes | static | 1 distinct of 3 pictures |
| 267 | 4 | nes-test-roms/mmc3_test/1-clocking.nes | pass | PASS: Blargg status 0 cycles=742418 resets=0 1-clocking Passed |
| 268 | 4 | nes-test-roms/mmc3_test/2-details.nes | pass | PASS: Blargg status 0 cycles=801981 resets=0 2-details Passed |
| 269 | 4 | nes-test-roms/mmc3_test/3-A12_clocking.nes | pass | PASS: Blargg status 0 cycles=742422 resets=0 3-A12_clocking Passed |
| 270 | 4 | nes-test-roms/mmc3_test/4-scanline_timing.nes | fail | FAIL: Blargg status 12 cycles=8634843 resets=0 Scanline 239 IRQ should occur later when $2000=$10 4-scanline_timing Failed #12 |
| 271 | 4 | nes-test-roms/mmc3_test/5-MMC3.nes | pass | PASS: Blargg status 0 cycles=682863 resets=0 5-MMC3 Passed |
| 272 | 4 | nes-test-roms/mmc3_test/6-MMC6.nes | fail | FAIL: Blargg status 3 cycles=802520 resets=0 IRQ shouldn't occur when reloading after counter normally reaches 0 6-MMC6 Failed #3 |
| 273 | 4 | nes-test-roms/mmc3_test_2/rom_singles/1-clocking.nes | pass | PASS: Blargg status 0 cycles=775714 resets=0 1-clocking Passed |
| 274 | 4 | nes-test-roms/mmc3_test_2/rom_singles/2-details.nes | pass | PASS: Blargg status 0 cycles=865057 resets=0 2-details Passed |
| 275 | 4 | nes-test-roms/mmc3_test_2/rom_singles/3-A12_clocking.nes | pass | PASS: Blargg status 0 cycles=775716 resets=0 3-A12_clocking Passed |
| 276 | 4 | nes-test-roms/mmc3_test_2/rom_singles/4-scanline_timing.nes | fail | FAIL: Blargg status 12 cycles=9054734 resets=0 Scanline 239 IRQ should occur later when $2000=$10 4-scanline_timing Failed #12 |
| 277 | 4 | nes-test-roms/mmc3_test_2/rom_singles/5-MMC3.nes | pass | PASS: Blargg status 0 cycles=745933 resets=0 5-MMC3 Passed |
| 278 | 4 | nes-test-roms/mmc3_test_2/rom_singles/6-MMC3_alt.nes | fail | FAIL: Blargg status 2 cycles=894834 resets=0 IRQ shouldn't be set when reloading to 0 due to counter naturally reaching 0 previously 6-MMC3_alt Failed #2 |
| 279 | 4 | nes-test-roms/other/BladeBuster.nes | runs | 3 distinct of 3 pictures |
| 280 | 4 | nes-test-roms/other/DROPOFF7.NES | static | 1 distinct of 3 pictures |
| 281 | 4 | nes-test-roms/other/high-hopes.nes | black | 1 distinct of 3 pictures |
| 282 | 4 | nes-test-roms/other/max-300.nes | runs | 3 distinct of 3 pictures |
| 283 | 4 | nes-test-roms/other/rastesam4.nes | runs | 3 distinct of 3 pictures |
| 284 | 4 | nes-test-roms/stomper/smwstomp.nes | runs | 3 distinct of 3 pictures |
| 285 | 5 | nes-test-roms/exram/mmc5exram.nes | runs | 3 distinct of 3 pictures |
| 286 | 5 | nes-test-roms/mmc5test/mmc5test.nes | static | 2 distinct of 3 pictures |
| 287 | 5 | nes-test-roms/mmc5test_v2/mmc5test.nes | runs | 3 distinct of 3 pictures |
| 288 | 5 | nes-test-roms/other/firefly.nes | runs | 3 distinct of 3 pictures |
| 289 | 7 | nes-test-roms/other/oam3.nes | static | 1 distinct of 3 pictures |
| 290 | 11 | nes-test-roms/other/fceuxd.nes | static | 1 distinct of 3 pictures |
| 291 | 11 | nes-test-roms/other/nestopia.nes | static | 1 distinct of 3 pictures |
| 292 | 11 | nes-test-roms/other/nintendulator.nes | static | 1 distinct of 3 pictures |
| 293 | 11 | nes-test-roms/other/test001.nes | runs | 3 distinct of 3 pictures |
| 294 | 22 | nes-test-roms/m22chrbankingtest/0-127.nes | runs | 3 distinct of 3 pictures |
| 295 | 28 | nes-test-roms/other/Streemerz_bundle.nes | runs | 3 distinct of 3 pictures |
| 296 | 28 | nes-test-roms/other/test28.nes | static | 1 distinct of 3 pictures |
| 297 | 34 | nes-test-roms/240pee/240pee-bnrom.nes | runs | 3 distinct of 3 pictures |
| 298 | ? | nes-test-roms/other/LINUSMUS.NES | load error | matnes-check: Invalid iNES header (expected a .nes file) |
