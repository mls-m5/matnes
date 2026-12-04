// Web UI check in a real (headless) Chromium: the simple page, the menu
// drawer, an unsupported-mapper message, a dropped ROM, "Your ROMs" kept over a
// reload (IndexedDB) and removed again, and the phone layout. Screenshots go to
// OUT_DIR. No game ROM is needed: SMOKE is the CC0 web/examples/ram-smoke.nes and
// the mapper-1 file is a generated empty header.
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
// A valid iNES header with mapper 1 (like Mega Man 2), 128 KiB PRG, CHR-RAM.
const mmc1 = Buffer.alloc(16 + 131072); Buffer.from('NES\x1a').copy(mmc1); mmc1[4] = 8; mmc1[5] = 0; mmc1[6] = 0x10;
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
  await page.setInputFiles('#rom', {name: 'Mega Man 2.nes', mimeType: 'application/octet-stream', buffer: mmc1});
  await page.waitForTimeout(800);
  const errorText = await page.textContent('#load-error-text');
  console.log('error box:', await page.isVisible('#load-error'), errorText);
  if (!/mapper 1 \(MMC1\)/.test(errorText)) fail('no MMC1 message');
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
  // Persistence over a reload
  await page.reload(); await page.waitForTimeout(3000);
  const names = await page.$$eval('#rom-list .play', b => b.map(x => x.textContent));
  console.log('stored after reload:', names);
  if (names.length !== 2) fail('expected 2 stored ROMs');
  await page.screenshot({path: `${out}/desktop-roms.png`, fullPage: true});
  await page.click('#rom-list li:nth-child(1) .play'); await page.waitForTimeout(800);
  console.log('status after stored play:', await page.textContent('#status'));
  await page.click('#rom-list li:has-text("Mega Man") .remove'); await page.waitForTimeout(500);
  const after = await page.$$eval('#rom-list .play', b => b.map(x => x.textContent));
  console.log('after remove:', after);
  if (after.length !== 1) fail('remove did not work');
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
