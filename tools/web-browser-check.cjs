// Web UI check in a real (headless) Chromium: the simple page, the menu
// drawer, an unsupported-mapper message, a dropped ROM, "Your ROMs" kept over a
// reload (IndexedDB) and removed again, zipped ROMs (single game, and the
// chooser for several), the board chooser for an unknown mapper 69 dump
// (remembered), battery saves (export, kept over a reload, import), pausing
// while the page is hidden (sound suspended, the tap-to-continue overlay), and
// the phone layout. Screenshots go to
// OUT_DIR. No game ROM is needed: SMOKE is the CC0 web/examples/ram-smoke.nes and
// the mapper-85 file is a generated empty header.
//
//   node tools/web-browser-check.cjs build/wasm/site build/screenshots web/examples/ram-smoke.nes
//
// Playwright comes from MATNES_PLAYWRIGHT (a module path) or `playwright`;
// MATNES_CHROMIUM picks the browser binary (otherwise Playwright's own).
const {chromium} = require(process.env.MATNES_PLAYWRIGHT || 'playwright');

const http = require('http'), fs = require('fs'), path = require('path');
const [root, out, smoke] = process.argv.slice(2);
if (!root || !out || !smoke) {
  console.error('usage: node tools/web-browser-check.cjs SITE_DIR OUT_DIR SMOKE.nes');
  process.exit(2);
}
fs.mkdirSync(out, {recursive: true});
const types = {'.html':'text/html','.js':'text/javascript','.wasm':'application/wasm','.ttf':'font/ttf'};
// A valid iNES header with mapper 85 (VRC7, not implemented), 128 KiB PRG, CHR-RAM.
const mmc5 = Buffer.alloc(16 + 131072); Buffer.from('NES\x1a').copy(mmc5); mmc5[4] = 8; mmc5[5] = 0; mmc5[6] = 0x50; mmc5[7] = 0x50;
// Zips written here with Node's zlib (real deflate), CRC-32 by table.
const zlib = require('zlib');
const crcTable = Array.from({length: 256}, (_, n) => { let c = n; for (let k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
const crc32 = (b) => { let c = 0xffffffff; for (const x of b) c = crcTable[(c ^ x) & 0xff] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
function makeZip(items) { // [{name, data: Buffer}] -> deflated zip
  const parts = [], central = []; let offset = 0;
  for (const {name, data} of items) {
    const packed = zlib.deflateRawSync(data), fileName = Buffer.from(name), crc = crc32(data);
    const local = Buffer.alloc(30); local.writeUInt32LE(0x04034b50, 0); local.writeUInt16LE(20, 4); local.writeUInt16LE(8, 8);
    local.writeUInt32LE(crc, 14); local.writeUInt32LE(packed.length, 18); local.writeUInt32LE(data.length, 22); local.writeUInt16LE(fileName.length, 26);
    const head = Buffer.alloc(46); head.writeUInt32LE(0x02014b50, 0); head.writeUInt16LE(20, 4); head.writeUInt16LE(20, 6); head.writeUInt16LE(8, 10);
    head.writeUInt32LE(crc, 16); head.writeUInt32LE(packed.length, 20); head.writeUInt32LE(data.length, 24); head.writeUInt16LE(fileName.length, 28); head.writeUInt32LE(offset, 42);
    parts.push(local, fileName, packed); central.push(head, fileName); offset += 30 + fileName.length + packed.length;
  }
  const dir = Buffer.concat(central), end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(items.length, 8); end.writeUInt16LE(items.length, 10); end.writeUInt32LE(dir.length, 12); end.writeUInt32LE(offset, 16);
  return Buffer.concat([...parts, dir, end]);
}
const fail = (m) => { console.log('FAIL ' + m); process.exitCode = 1; };
const server = http.createServer((q, r) => {
  const u = decodeURIComponent(q.url.split('?')[0]); const p = path.join(root, u === '/' ? 'index.html' : u);
  fs.readFile(p, (e, d) => { if (e) { r.writeHead(404); r.end(); return; } r.writeHead(200, {'Content-Type': types[path.extname(p)] || 'application/octet-stream'}); r.end(d); });
}).listen(0, async () => {
  const url = `http://localhost:${server.address().port}/`;
  const browser = await chromium.launch({executablePath: process.env.MATNES_CHROMIUM || undefined, args: ['--use-gl=swiftshader', '--enable-unsafe-swiftshader']});
  const context = await browser.newContext({viewport: {width: 1280, height: 900}});
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', e => errors.push(e.message));
  page.on('console', m => { if (m.type() === 'error') errors.push(m.text()); });
  await page.goto(url); await page.waitForTimeout(3000);
  await page.screenshot({path: `${out}/desktop.png`});
  // Menu
  await page.keyboard.press('Escape'); await page.waitForTimeout(300);
  if (await page.isHidden('#drawer')) fail('Esc did not open the menu');
  await page.screenshot({path: `${out}/desktop-menu.png`});
  await page.click('#menu-close');
  // Unsupported mapper
  await page.setInputFiles('#rom', {name: 'Mapper Five.nes', mimeType: 'application/octet-stream', buffer: mmc5});
  await page.waitForTimeout(800);
  const errorText = await page.textContent('#load-error-text');
  console.log('error box:', await page.isVisible('#load-error'), errorText);
  if (!/mapper 85 \(VRC7\)/.test(errorText)) fail('no VRC7 message');
  await page.screenshot({path: `${out}/desktop-unsupported.png`});
  await page.click('#load-error-close');
  // Drop a working ROM.
  const bytes = [...fs.readFileSync(smoke)];
  await page.evaluate((data) => {
    const dt = new DataTransfer();
    dt.items.add(new File([new Uint8Array(data)], 'ram-smoke.nes'));
    for (const type of ['dragenter', 'dragover', 'drop']) window.dispatchEvent(new DragEvent(type, {dataTransfer: dt, bubbles: true, cancelable: true}));
  }, bytes);
  await page.waitForTimeout(1000);
  console.log('status after drop:', await page.textContent('#status'), '| error hidden:', await page.isHidden('#load-error'));
  // A zip with one game starts at once; one with two shows the chooser.
  const smokeBytes = fs.readFileSync(smoke);
  const otherRom = Buffer.from(smokeBytes); otherRom[otherRom.length - 1] ^= 0xff; // Same game, other CRC.
  await page.setInputFiles('#rom', {name: 'Smoke.zip', mimeType: 'application/zip', buffer: makeZip([{name: 'Smoke.nes', data: smokeBytes}])});
  await page.waitForTimeout(800);
  console.log('status after single zip:', await page.textContent('#status'));
  if (!/Playing Smoke\.zip/.test(await page.textContent('#status'))) fail('single-game zip did not start');
  await page.setInputFiles('#rom', {name: 'Two.zip', mimeType: 'application/zip',
    buffer: makeZip([{name: 'games/First.nes', data: smokeBytes}, {name: 'games/Second.nes', data: otherRom}])});
  await page.waitForTimeout(500);
  const choices = await page.$$eval('#zip-choice-list button', b => b.map(x => x.textContent));
  console.log('zip chooser:', await page.isVisible('#zip-choice'), choices);
  if (choices.join() !== 'First,Second') fail('zip chooser lists the wrong games');
  await page.screenshot({path: `${out}/desktop-zip-choice.png`});
  await page.keyboard.press('Escape'); await page.waitForTimeout(200);
  if (await page.isVisible('#zip-choice') || !/No game chosen/.test(await page.textContent('#status'))) fail('Esc did not cancel the chooser');
  await page.setInputFiles('#rom', {name: 'Two.zip', mimeType: 'application/zip',
    buffer: makeZip([{name: 'games/First.nes', data: smokeBytes}, {name: 'games/Second.nes', data: otherRom}])});
  await page.waitForTimeout(500);
  await page.click('#zip-choice-list button:has-text("Second")'); await page.waitForTimeout(800);
  console.log('status after choice:', await page.textContent('#status'));
  if (!/Playing Two\.zip: Second\.nes/.test(await page.textContent('#status'))) fail('chosen zip entry did not start');
  // An unknown mapper 69 dump (generated: all-zero PRG): the board chooser,
  // remembered with the stored ROM.
  const unknown69 = Buffer.alloc(16 + 32768 + 8192); Buffer.from('NES\x1a').copy(unknown69);
  unknown69[4] = 2; unknown69[5] = 1; unknown69[6] = 0x50; unknown69[7] = 0x40;
  await page.setInputFiles('#rom', {name: 'Own Sunsoft.nes', mimeType: 'application/octet-stream', buffer: unknown69});
  await page.waitForTimeout(500);
  if (!await page.isVisible('#board-choice')) fail('no board chooser for an unknown mapper 69 dump');
  await page.check('#board-5b'); await page.check('#region-pal');
  await page.screenshot({path: `${out}/desktop-board-choice.png`});
  await page.click('#board-choice-start'); await page.waitForTimeout(800);
  console.log('status after board choice:', await page.textContent('#status'), '|', await page.textContent('#rom-info'));
  if (!/Playing Own Sunsoft/.test(await page.textContent('#status')) || !/5b/i.test(await page.textContent('#rom-info'))) fail('chosen board did not start');
  // Battery save: a generated MMC1 board with battery RAM whose program does
  // INC $6000 at every power-on. Export, reload, import.
  const counter = Buffer.alloc(16 + 32768); Buffer.from('NES\x1a').copy(counter); counter[4] = 2; counter[6] = 0x12;
  Buffer.from([0xee, 0x00, 0x60, 0x4c, 0x03, 0xc0]).copy(counter, 16 + 16384);      // $C000: INC $6000 / JMP $C003
  Buffer.from([0x00, 0xc0, 0x00, 0xc0, 0x00, 0xc0]).copy(counter, 16 + 32768 - 6);  // NMI, RESET, IRQ = $C000
  const exportSav = async () => {
    await page.$eval('#drawer', (d) => { d.hidden = false; });
    await page.$eval('details:has(#export-sav)', (d) => { d.open = true; });
    const [file] = await Promise.all([page.waitForEvent('download'), page.click('#export-sav')]);
    const bytes = fs.readFileSync(await file.path());
    await page.$eval('#drawer', (d) => { d.hidden = true; });
    return bytes;
  };
  await page.setInputFiles('#rom', {name: 'Counter.nes', mimeType: 'application/octet-stream', buffer: counter});
  await page.waitForTimeout(800);
  let sav = await exportSav();
  console.log('battery save after the first start:', sav.length, sav[0]);
  if (sav.length !== 8192 || sav[0] !== 1) fail('battery save not exported after the first start');
  // Persistence over a reload
  await page.reload(); await page.waitForTimeout(3000);
  const names = await page.$$eval('#rom-list .play', b => b.map(x => x.textContent));
  console.log('stored after reload:', names);
  // Smoke (the dropped .nes and Smoke.zip share one CRC: kept once, newest name), Two.zip: Second, Mapper Five.
  if (names.length !== 5 || !names.includes('Two.zip: Second')) fail('expected 5 stored ROMs');
  await page.click('#rom-list li:has-text("Counter") .play'); await page.waitForTimeout(800);
  sav = await exportSav();
  console.log('battery save after a reload and a new start:', sav[0]);
  if (sav[0] !== 2) fail('the battery save was not restored after a reload');
  const imported = Buffer.alloc(8192); imported[0] = 40;
  await page.$eval('#drawer', (d) => { d.hidden = false; });
  await page.setInputFiles('#import-sav', {name: 'Counter.sav', mimeType: 'application/octet-stream', buffer: imported});
  await page.waitForTimeout(500);
  console.log('import:', await page.textContent('#status'));
  await page.$eval('#drawer', (d) => { d.hidden = true; });
  sav = await exportSav();
  if (sav[0] !== 41) fail('the imported .sav was not used (expected 41, got ' + sav[0] + ')');
  await page.$eval('#drawer', (d) => { d.hidden = false; });
  await page.setInputFiles('#import-sav', {name: 'Wrong.sav', mimeType: 'application/octet-stream', buffer: Buffer.alloc(100)});
  await page.waitForTimeout(300);
  if (!/has 100 bytes/.test(await page.textContent('#status'))) fail('a wrong-size .sav was not refused');
  await page.$eval('#drawer', (d) => { d.hidden = true; });
  await page.click('#rom-list li:has-text("Own Sunsoft") .play'); await page.waitForTimeout(800);
  console.log('stored unknown dump:', await page.textContent('#status'), '| chooser shown:', await page.isVisible('#board-choice'));
  if (await page.isVisible('#board-choice') || !/Playing Own Sunsoft/.test(await page.textContent('#status'))) fail('the chosen board was not remembered');
  if (await page.$eval('#board-again', (button) => button.hidden)) fail('no way to choose the board again');
  await page.screenshot({path: `${out}/desktop-roms.png`, fullPage: true});
  await page.click('#rom-list li:has-text("Smoke") .play'); await page.waitForTimeout(800);
  console.log('status after stored play:', await page.textContent('#status'));
  await page.click('#rom-list li:has-text("Mapper Five") .remove'); await page.waitForTimeout(500);
  const after = await page.$$eval('#rom-list .play', b => b.map(x => x.textContent));
  console.log('after remove:', after);
  if (after.length !== 4) fail('remove did not work');
  // Hiding the page pauses the game and suspends the sound; showing it resumes.
  const setVisibility = (hidden) => page.evaluate((h) => {
    Object.defineProperty(document, 'hidden', {value: h, configurable: true});
    Object.defineProperty(document, 'visibilityState', {value: h ? 'hidden' : 'visible', configurable: true});
    document.dispatchEvent(new Event('visibilitychange'));
  }, hidden);
  await page.click('#screen'); // A gesture: the AudioContext exists and runs.
  await page.waitForTimeout(300);
  const picture = () => page.evaluate(() => wasm._matnes_picture_number());
  await setVisibility(true);
  await page.waitForTimeout(200);
  const hiddenAt = await picture();
  await page.waitForTimeout(700);
  const hiddenState = await page.evaluate(() => ({audio: audioContext && audioContext.state, paused}));
  console.log('hidden:', hiddenAt, await picture(), hiddenState);
  if (await picture() !== hiddenAt || !hiddenState.paused) fail('the game ran while the page was hidden');
  if (hiddenState.audio && hiddenState.audio !== 'suspended') fail('sound kept playing while hidden');
  await setVisibility(false);
  await page.waitForTimeout(700);
  const shown = await page.evaluate(() => ({audio: audioContext && audioContext.state, paused}));
  const resumedAt = await picture();
  console.log('shown again:', resumedAt, shown);
  if (shown.paused || resumedAt <= hiddenAt || resumedAt > hiddenAt + 60) fail('no clean resume after the page came back');
  // A browser that wants a tap before sound resumes: the overlay asks for it.
  await page.evaluate(() => { audioContext.resume = () => Promise.resolve(); });
  await setVisibility(true);
  await page.waitForTimeout(200);
  await setVisibility(false);
  await page.waitForTimeout(300);
  const overlay = await page.isVisible('#resume-overlay');
  await page.evaluate(() => { delete audioContext.resume; });
  if (!overlay) fail('no "tap to continue" overlay');
  await page.screenshot({path: `${out}/desktop-resume-overlay.png`});
  await page.click('#resume-overlay'); await page.waitForTimeout(300);
  if (await page.isVisible('#resume-overlay') || await page.evaluate(() => paused)) fail('the overlay did not resume');
  // Phone
  const phone = await browser.newContext({viewport: {width: 390, height: 844}, deviceScaleFactor: 2, isMobile: true, hasTouch: true});
  const p2 = await phone.newPage();
  p2.on('pageerror', e => errors.push('phone: ' + e.message));
  await p2.goto(url); await p2.waitForTimeout(3000);
  await p2.screenshot({path: `${out}/phone.png`, fullPage: true});
  const overflow = await p2.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  console.log('phone horizontal overflow px:', overflow);
  if (overflow > 0) fail('phone page scrolls sideways');
  await p2.click('#menu-button'); await p2.waitForTimeout(300);
  await p2.click('#drawer summary:has-text("Buttons")');
  await p2.screenshot({path: `${out}/phone-menu.png`});
  console.log('errors:', errors);
  if (errors.length) fail('page errors');
  await browser.close(); server.close();
  console.log(process.exitCode ? 'web browser check FAILED' : 'web browser check passed');
});
