# TODO – matnes

**Goal:** Play *Mr. Gimmick* (Scandinavia, PAL) and *Batman: Return of the Joker* (Europe, PAL) – only the European releases, each at its original speed, with picture, sound and controller on a Raspberry Pi Zero 2 W. Evaluate the ESP32-S3 once the core works.

**Implementation plan for Sol:** Follow the [game roadmap](docs/sunsoft-roadmap.md) from A1. Each stage describes the implementation, test cases and acceptance criteria.

## 1. Run a CPU test without graphics

- [x] Add a regression test that runs `LDA #$42; STA $10` from RAM via `Cpu::tick()` and verifies that `$0010` becomes `$42`.
- [x] Fix operand fetching in `src/cpu.cpp`, the instruction pointer in `src/instruction-lookup.h` and opcode `$85` (`STA`, not `STY`) in `src/instruction-mode.h`.
- [x] Add a build and test target for the CPU core that does not require MatGui or SDL.

## 2. Boot a minimal iNES ROM

- [x] Fix the iNES 1.0 reader: read the full 16-byte header, validate the sizes and read PRG and CHR data with the correct size units.
- [x] Connect a mapper 0 cartridge (NROM) to the bus. Fix the 16-bit program counter and read the reset vector from `$FFFC–$FFFD` in the correct byte order.
- [x] Run the same test program from a minimal ROM and check that it writes `$42` to RAM after reset.
- [ ] Add a test runner for [`nestest`](https://www.nesdev.org/wiki/Emulator_tests): start at `$C000`, compare the CPU state before each instruction with the reference log and print the first mismatch.
- [ ] Then add support for Blargg's [`instr_test-v5`](https://github.com/christopherpow/nes-test-roms/blob/master/instr_test-v5/readme.txt). Wait until the ROM has initialized the result field; then read the status at `$6000` and print the diagnostic text from `$6004`. Use a time limit and return an error code on a failed test or timeout.

## Tooling: write our own ROMs

- [x] Make the project's assembler generate correct 6502 bytes and build a complete mapper 0 ROM from `.asm` with labels and a reset vector. See [ASM1–ASM3 in the game roadmap](docs/sunsoft-roadmap.md#tooling-track-build-your-own-nes-roms-with-the-projects-assembler).
- [ ] Extend the assembler (expressions, constants, include/incbin, CHR graphics) and write our own platform game, [Rostbit](docs/game-design.md), that runs on the emulator. See ASM4, ASM5 and SPEL1–SPEL3 in the game roadmap.
- [ ] Debugging: debug output to the terminal, symbol file, breakpoints and memory dump headless (DBG1), then a debugger view with memory, PPU and mapper in native and web (DBG2).
- [ ] Save and load the entire machine state, record and play back input per frame, memory dumps, quick saves, rewind and RAM search (ST1–ST3).
- [ ] Our own small test ROMs per feature (TROM) and a preloaded demo in the web version (WEBBDEMO).

## 3. Get picture, controllers and basic sound

- [ ] Connect the CPU and PPU with NTSC timing. Implement PPU registers, backgrounds, sprites, OAM DMA and vblank/NMI. Verify with a simple graphics test ROM before the game tests.
- [ ] Add controller input and sound from the NES's standard APU. Keep the core independent of window, display and audio output.

## 4. Play Batman and Gimmick!

- [ ] Implement [mapper 69 (Sunsoft FME-7)](https://www.nesdev.org/wiki/Sunsoft_FME-7): PRG/CHR bank switching, controllable nametable mirroring and an IRQ counter based on CPU cycles. Test bank switching and IRQ separately.
- [ ] Make the first level of *Batman: Return of the Joker* (Europe) playable with correct picture, sound and controller. Use an established emulator for comparison when results differ.
- [ ] Implement PAL clocking for CPU/PPU/APU. Verify *Mr. Gimmick* against the Scandinavian release with correct picture, sound and game speed (about 50 Hz); no expansion audio required.
- [ ] For both games: pass the endgame, replay and performance gates G/H in the game roadmap.
- [ ] Optional afterwards: add [Sunsoft 5B expansion audio](https://www.nesdev.org/wiki/Sunsoft_5B_audio) for the Japanese *Gimmick!* (NTSC).

## Display presentation on desktop and web

See the [roadmap for picture and frame pacing](docs/rendering-roadmap.md) for the order of work and how each step is verified.

- [ ] Use a shared OpenGL renderer in C++ (WebGL 2 via Emscripten). Test with a scrolling pattern drawn line by line into a work buffer. Swap buffers at emulated vblank and show only complete frames.
- [ ] Default: no jitter. The European games run at 60 Hz on an NTSC machine (like the American versions) with presentation locked to the display; PAL 50 Hz is available as an option. Keep the number of CPU/PPU cycles per emulated frame and adapt the audio output with resampling.
- [ ] Offer exact NES speed as an alternative. If the display's refresh rate does not fit within the allowed speed adjustment, keep NES speed rather than changing the game speed noticeably. Measure presentation intervals and dropped frames on both desktop and web.

## Web version

- [x] Build a static WebAssembly demo with a bundled test ROM and a local file picker. Keep ROM parsing and emulation in C++; use JavaScript only for the browser interface.
- [ ] Once the core can show a picture and play sound: connect the web's rendering, audio and controllers to the same C++ core.

## 5. Measure on the Pi and evaluate the ESP32-S3

See PI1–PI4 in the [game roadmap](docs/sunsoft-roadmap.md): aarch64 build, GLES 2.0 for the Pi Zero 2 W, performance and the Pi as a game console.

- [ ] Measure emulation time and frame transfer separately on the Pi Zero 2 W. Aim for stable PAL and NTSC speed respectively (about 20.0 and 16.6 ms per frame) without audio dropouts. Also measure emulated frames per second without video output or speed limiting.
- [ ] Reuse the frame buffer and texture in the Pi version instead of creating them on every redraw. Then optimize based on the measurements.
- [ ] Native 50 Hz on a TV (owner wish 2026-12-05): when the display offers 1080p50/720p50 and a PAL game runs, offer (or choose under auto) 50 Hz with the PAL machine locked to it. Tested on the owner's Philips 436M6VBP monitor: it accepts 1080p50 but its panel converts to 60 Hz (even judder, also with the test pattern), so this needs a real 50 Hz TV to verify.
- [ ] Variable refresh (VRR/FreeSync/G-Sync) on desktops: present at the machine's own rate.
- [ ] Pixel smoothing measured on the Pi 4 at 1080p60 (2026-12-05): rounded 1.10 ms, smooth 3.42 ms per picture on the CPU; all 60 Hz presentations new, but smooth skipped more pictures (44 vs 13 in 600). Consider moving the 2xBR pass to the GPU or a worker thread before recommending it on the Pi.
- [ ] Volume control (owner wish 2026-12-05): a VOLUME row in the pause menu (and keys/controller shortcut), saved per computer; scale the PCM before queueing, no clipping.
- [ ] Try a separate ESP32-S3 frontend. Measure RAM, display bandwidth and audio on the actual board. Evaluate RGB565 and line buffers if a full frame buffer takes too much RAM.

## Graphics analysis

- [x] Sprite dump: what the PPU really fetched for sprites each line (mid-frame bank switches and flicker included), grouped into composites and saved once per shape and palette as PNG + JSON (`matnes-check sprites`, Shift+F12 in `matnes`). See [docs/graphics-dumps.md](docs/graphics-dumps.md).
- [x] Level map: the background layer pasted into large maps by following the scroll, with status bars dropped and one map per connected section (`matnes-check map`, Ctrl+F12 in `matnes`).
