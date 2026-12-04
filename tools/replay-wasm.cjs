#!/usr/bin/env node
// G: the WASM side of a native/WASM replay comparison.
//   node tools/replay-wasm.cjs build/wasm/site ROM.nes REC.mnr CHECKPOINTS.txt > wasm.txt
//   matnes-check replay --rom ROM.nes --play REC.mnr --checkpoints CHECKPOINTS.txt --out native.txt
//   diff native.txt wasm.txt   (or: matnes-check replay ... --expect wasm.txt)
// Output is the same checkpoint text as `matnes-check replay`.
'use strict';
const fs = require('node:fs');
const path = require('node:path');

async function main() {
  const [site, rom, recording, checkpoints] = process.argv.slice(2);
  if (!checkpoints) throw new Error('usage: replay-wasm.cjs SITE_DIR ROM.nes REC.mnr CHECKPOINTS.txt');
  const createMatnes = require(path.resolve(site, 'matnes.js'));
  const wasm = await createMatnes({wasmBinary: fs.readFileSync(path.resolve(site, 'matnes.wasm'))});
  const put = (bytes) => {
    const at = wasm._malloc(bytes.length);
    wasm.HEAPU8.set(bytes, at);
    return [at, bytes.length];
  };
  const text = wasm.UTF8ToString(wasm._matnes_replay_rom(...put(fs.readFileSync(rom)), ...put(fs.readFileSync(recording)),
                                                         ...put(fs.readFileSync(checkpoints))));
  if (text.startsWith('error: ')) throw new Error(text.slice(7));
  process.stdout.write(text);
}

main().catch((error) => {
  console.error('replay-wasm: ' + error.message);
  process.exitCode = 1;
});
