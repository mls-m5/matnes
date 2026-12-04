#!/usr/bin/env node
// Web smoke tests through the real WASM site build (no browser, no WebGL):
//   node tools/web-smoke.cjs [TROM_DIR]
// Run from the repository root after the Emscripten build (build/wasm/site).
// TROM_DIR, if given, holds own CC0 test ROMs built natively (fme7.nes,
// pal-ntsc.nes); they are run in WASM through the blargg RAM protocol.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const site = './build/wasm/site/';
const createMatnes = require(require('node:path').resolve(site, 'matnes.js'));

async function smokeTest() {
  const wasm = await createMatnes({wasmBinary: fs.readFileSync(site + 'matnes.wasm')});
  assert.match(wasm.UTF8ToString(wasm._matnes_version()), /^\d+\.\d+\.\d+\.([0-9a-f]+(-dirty)?|unknown)$/);
  // A1 through the web API: 60 Hz (NTSC), PAL and board-profile choices.
  const rom = fs.readFileSync(site + 'examples/ram-smoke.nes');
  const ptr = wasm._malloc(rom.length);
  assert(ptr);
  try {
    wasm.HEAPU8.set(rom, ptr);
    assert.equal(wasm._matnes_load(ptr, rom.length, 5), 0); // Unknown choice.
    assert.equal(wasm._matnes_rom_crc(ptr, rom.length), 0x7E0421CB); // Per-game settings key.
    assert.equal(wasm._matnes_rom_crc(ptr, 8), -1);
    // auto (NTSC header), 60 Hz, PAL locked, exact PAL, profile.
    for (const [choice, region, mode] of [[0, 0, 1], [1, 0, 1], [2, 1, 2], [3, 1, 3], [4, 0, 4]]) {
      assert.equal(wasm._matnes_load(ptr, rom.length, choice), 1);
      assert.equal(wasm._matnes_region(), region);
      assert.equal(wasm._matnes_mode(), mode);
      assert.equal(wasm._matnes_step_pictures(1), 1);
      assert.equal(wasm._matnes_read_ram(0x10), 0x42);
    }
  } finally {
    wasm._free(ptr);
  }
  // WEBBDEMO and C4: the embedded controller program draws a picture
  // and B on pad 1 moves its sprite one pixel per picture.
  for (const choice of [0, 3]) { // NTSC and exact PAL.
    assert.equal(wasm._matnes_load_demo(choice), 1);
    assert.equal(wasm._matnes_step_pictures(20), 20);
    assert(wasm._matnes_picture_checksum() > 0);
    assert.equal(wasm._matnes_read_ram(0x13), 120);
    wasm._matnes_set_buttons(0, 0x02);
    assert.equal(wasm._matnes_step_pictures(30), 30);
    const x = wasm._matnes_read_ram(0x13);
    assert(x >= 148 && x <= 151, 'sprite X ' + x);
  }
  // DBG2 side panel API: read-only views, steps and RAM search.
  wasm._matnes_set_debugging(1);
  assert.equal(wasm._matnes_step_pictures(1), 1);
  assert.match(wasm.UTF8ToString(wasm._matnes_debug_text(0)), /PC:\$[0-9A-F]{4}/);
  assert.match(wasm.UTF8ToString(wasm._matnes_debug_text(3)), /NROM-128/);
  assert.match(wasm.UTF8ToString(wasm._matnes_debug_text(5)), /^0000:/);
  for (const [which, width, height] of [[0, 256, 128], [1, 512, 480], [2, 256, 32]]) {
    assert(wasm._matnes_debug_image(which, 0));
    assert.equal(wasm._matnes_debug_image_width(), width);
    assert.equal(wasm._matnes_debug_image_height(), height);
  }
  assert.equal(wasm._matnes_step_instruction(), 1);
  assert.equal(wasm._matnes_search_start(), 2048);
  wasm._matnes_set_buttons(0, 0x02);           // B: sprite X ($13) increases.
  assert.equal(wasm._matnes_step_pictures(1), 1);
  assert(wasm._matnes_search_filter(2, 0) >= 1); // Increased.
  assert.match(wasm.UTF8ToString(wasm._matnes_search_results()), /0013=/);
  // LAT: run-ahead on and off again while the demo runs.
  wasm._matnes_set_run_ahead(2);
  assert.equal(wasm._matnes_step_pictures(3), 3);
  wasm._matnes_set_run_ahead(0);
  wasm._matnes_lock(0x13, 0x40);
  assert.equal(wasm._matnes_step_pictures(2), 2);
  assert.equal(wasm._matnes_read_ram(0x13), 0x40);
  // E4: PCM from emulated time once the page enables audio.
  wasm._matnes_set_audio_rate(48000);
  assert.equal(wasm._matnes_load_demo(0), 1);
  assert.equal(wasm._matnes_step_pictures(10), 10); // Frontends drain every picture.
  const available = wasm._matnes_audio_available();
  assert(available > 7500 && available < 8100, 'samples ' + available); // ~799 per picture.
  const scratch = wasm._malloc(available * 4);
  assert.equal(wasm._matnes_read_audio(scratch, available), available);
  wasm._free(scratch);
  assert.equal(wasm._matnes_audio_available(), 0);
  wasm._matnes_set_paused(1);
  assert.equal(wasm._matnes_audio_available(), 0);
  // ST3 in the page: slots, a rejected upload, rewind and a recording.
  assert.equal(wasm._matnes_load_demo(0), 1);
  wasm._matnes_set_buttons(0, 0x02);
  assert.equal(wasm._matnes_step_pictures(10), 10);
  assert.equal(wasm._matnes_save_slot(2), 1);
  const savedX = wasm._matnes_read_ram(0x13);
  const size = wasm._matnes_slot_size(2);
  assert(size > 1000);
  const saved = wasm.HEAPU8.slice(wasm._matnes_slot_data(2), wasm._matnes_slot_data(2) + size);
  assert.equal(wasm._matnes_step_pictures(10), 10);
  assert.notEqual(wasm._matnes_read_ram(0x13), savedX);
  assert.equal(wasm._matnes_load_slot(2), 1);
  assert.equal(wasm._matnes_read_ram(0x13), savedX);
  const junk = wasm._malloc(16);
  assert.equal(wasm._matnes_import_slot(3, junk, 16), 0);
  wasm._free(junk);
  const copy = wasm._malloc(size);
  wasm.HEAPU8.set(saved, copy);
  assert.equal(wasm._matnes_import_slot(4, copy, size), 1);
  wasm._free(copy);
  assert.equal(wasm._matnes_step_pictures(130), 130);
  assert.equal(wasm._matnes_rewind_depth(), 1);
  assert.equal(wasm._matnes_rewind_step(), 1);
  assert.equal(wasm._matnes_start_recording(), 1);
  wasm._matnes_set_buttons(0, 0x02); // Rewind and slot loads release the pads.
  const startX = wasm._matnes_read_ram(0x13);
  assert.equal(wasm._matnes_step_pictures(20), 20);
  const endX = wasm._matnes_read_ram(0x13);
  const text = wasm.UTF8ToString(wasm._matnes_stop_recording());
  assert.match(text, /^MATNES-RECORDING 1/);
  assert(endX > startX);
  const bytes = Buffer.from(text);
  const rec = wasm._malloc(bytes.length);
  wasm.HEAPU8.set(bytes, rec);
  assert.equal(wasm._matnes_play_recording(rec, bytes.length), 1);
  wasm._free(rec);
  assert.equal(wasm._matnes_step_pictures(20), 20);
  assert.equal(wasm._matnes_read_ram(0x13), endX);
}

// WEBBDEMO menu: every own program is assembled in WASM and runs; Rostbit's
// whole-game recording reaches the won boss fight with the native score.
async function programTest() {
  const wasm = await createMatnes({wasmBinary: fs.readFileSync(site + 'matnes.wasm')});
  const count = wasm._matnes_program_count();
  assert(count >= 10, 'programs ' + count);
  assert.equal(wasm.UTF8ToString(wasm._matnes_program_name(0)), 'Rostbit');
  assert.equal(wasm._matnes_build_program(count), 0);
  let rostbit = null;
  for (let index = 0; index < count; ++index) {
    const name = wasm.UTF8ToString(wasm._matnes_program_name(index));
    assert(wasm.UTF8ToString(wasm._matnes_program_about(index)).length > 0, name);
    const address = wasm._matnes_build_program(index);
    assert(address, name + ': ' + wasm.UTF8ToString(wasm._matnes_error()));
    const bytes = wasm.HEAPU8.slice(address, address + wasm._matnes_program_size());
    if (index === 0) rostbit = bytes;
    const at = wasm._malloc(bytes.length);
    wasm.HEAPU8.set(bytes, at);
    assert.equal(wasm._matnes_load(at, bytes.length, 0), 1, name);
    wasm._free(at);
    assert.equal(wasm._matnes_step_pictures(120), 120, name);
    if (name !== 'latency') assert(wasm._matnes_picture_checksum() > 0, name + ' draws nothing');
  }
  const at = wasm._malloc(rostbit.length);
  wasm.HEAPU8.set(rostbit, at);
  const crc = (wasm._matnes_rom_crc(at, rostbit.length) >>> 0).toString(16).toUpperCase().padStart(8, '0');
  assert.equal(wasm._matnes_load(at, rostbit.length, 0), 1);
  wasm._free(at);
  const text = fs.readFileSync('test/rostbit-game.mnr', 'utf8').replace('rom-crc 00000000', 'rom-crc ' + crc);
  const bytes = Buffer.from(text);
  const rec = wasm._malloc(bytes.length);
  wasm.HEAPU8.set(bytes, rec);
  assert.equal(wasm._matnes_play_recording(rec, bytes.length), 1, wasm.UTF8ToString(wasm._matnes_error()));
  wasm._free(rec);
  assert.equal(wasm._matnes_step_pictures(4199), 4199);
  assert.equal(wasm._matnes_read_ram(0x12), 2); // The level-clear screen.
  const score = [0, 1, 2, 3, 4, 5].map((i) => wasm._matnes_read_ram(0x44 + i)).join('');
  assert.equal(score, '007630');
}

programTest().catch(error => {
  console.error(error);
  process.exitCode = 1;
});

// G: the same replay with checkpoints gives the native golden status.
async function replayTest() {
  const wasm = await createMatnes({wasmBinary: fs.readFileSync(site + 'matnes.wasm')});
  const put = (text) => {
    const bytes = Buffer.from(text);
    const at = wasm._malloc(bytes.length);
    wasm.HEAPU8.set(bytes, at);
    return [at, bytes.length];
  };
  const [rec, recLength] = put(fs.readFileSync('test/data/controller.mnr', 'utf8'));
  const [list, listLength] = put(fs.readFileSync('test/data/controller.checkpoints', 'utf8'));
  const actual = wasm.UTF8ToString(wasm._matnes_replay_demo(rec, recLength, list, listLength));
  assert.equal(actual, fs.readFileSync('test/data/controller.golden', 'utf8'));
}

replayTest().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
smokeTest().catch(error => {
  console.error(error);
  process.exitCode = 1;
});

// Own mapper/PPU test ROMs (TROM fme7, pal-ntsc) in WASM: blargg $6000 = 0.
async function tromTest(dir) {
  const wasm = await createMatnes({wasmBinary: fs.readFileSync(site + 'matnes.wasm')});
  for (const [file, board, regions] of [['fme7.nes', 1, [0]], ['pal-ntsc.nes', 0, [0, 1]]]) {
    const rom = fs.readFileSync(dir + '/' + file);
    for (const region of regions) {
      const at = wasm._malloc(rom.length);
      wasm.HEAPU8.set(rom, at);
      assert.equal(wasm._matnes_load_explicit(at, rom.length, board, region), 1, wasm.UTF8ToString(wasm._matnes_error()));
      wasm._free(at);
      let status = -1;
      for (let picture = 0; picture < 600 && status !== 0; ++picture) {
        assert.equal(wasm._matnes_step_pictures(1), 1);
        const signed = wasm._matnes_peek(0x6001) === 0xde && wasm._matnes_peek(0x6002) === 0xb0 &&
                       wasm._matnes_peek(0x6003) === 0x61;
        if (signed) status = wasm._matnes_peek(0x6000);
      }
      assert.equal(status, 0, `${file} region ${region}: blargg status ${status}`);
    }
  }
}

if (process.argv[2]) {
  tromTest(process.argv[2]).catch(error => {
    console.error(error);
    process.exitCode = 1;
  });
}
