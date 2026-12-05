// Phone check in a real (headless) Chromium with mobile emulation: the touch
// controls (shown on a touch screen, D-pad with diagonals and sliding, two
// fingers at once, sliding from A to B, release), their portrait and
// landscape layouts, the size setting, and the installable web app (manifest,
// service worker, offline start, the update prompt for a new version).
// Screenshots go to OUT_DIR (touch-portrait.png, touch-landscape.png,
// touch-update.png).
//
//   node tools/web-touch-check.cjs build/wasm/site build/screenshots
//
// Playwright comes from MATNES_PLAYWRIGHT (a module path) or `playwright`;
// MATNES_CHROMIUM picks the browser binary (otherwise Playwright's own).
const {chromium} = require(process.env.MATNES_PLAYWRIGHT || 'playwright');
const http = require('http'), fs = require('fs'), path = require('path');

const [root, out] = process.argv.slice(2);
if (!root || !out) {
  console.error('usage: node tools/web-touch-check.cjs SITE_DIR OUT_DIR');
  process.exit(2);
}
fs.mkdirSync(out, {recursive: true});
const types = {'.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.ttf': 'font/ttf',
               '.json': 'application/manifest+json', '.png': 'image/png'};
let swSuffix = ''; // Set to serve a "new version" of sw.js.
const server = http.createServer((q, r) => {
  const u = decodeURIComponent(q.url.split('?')[0]);
  const p = path.join(root, u === '/' ? 'index.html' : u);
  fs.readFile(p, (e, d) => {
    if (e) { r.writeHead(404); r.end(); return; }
    if (u === '/sw.js' && swSuffix) d = Buffer.from(d.toString().replace(/const VERSION = "([^"]*)"/, `const VERSION = "$1${swSuffix}"`));
    r.writeHead(200, {'Content-Type': types[path.extname(p)] || 'application/octet-stream', 'Cache-Control': 'no-cache'});
    r.end(d);
  });
});

let failed = false;
const fail = (message) => { console.log('FAIL ' + message); failed = true; };
const check = (ok, message) => { if (!ok) fail(message); else console.log('ok   ' + message); };
const UP = 0x10, DOWN = 0x20, LEFT = 0x40, RIGHT = 0x80, A = 0x01, B = 0x02, START = 0x08;

async function phone(browser, width, height) {
  const context = await browser.newContext({viewport: {width, height}, deviceScaleFactor: 2, isMobile: true, hasTouch: true});
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
  return {context, page, errors};
}
// The last mask app.js gave player 1 (wraps the WebAssembly call).
async function watchButtons(page) {
  await page.waitForFunction(() => typeof wasm !== 'undefined' && wasm && wasm._matnes_loaded() === 1, null, {timeout: 20000});
  await page.evaluate(() => {
    const original = wasm._matnes_set_buttons;
    window.lastMask = 0;
    wasm._matnes_set_buttons = (port, mask) => { if (port === 0) window.lastMask = mask; return original(port, mask); };
  });
}
const centre = async (page, selector, fx = 0.5, fy = 0.5) => {
  const box = await page.locator(selector).boundingBox();
  return {x: box.x + box.width * fx, y: box.y + box.height * fy};
};
async function touches(cdp, type, points) {
  await cdp.send('Input.dispatchTouchEvent', {type, touchPoints: points.map((p, id) => ({x: p.x, y: p.y, id}))});
}
const settle = (page) => page.waitForTimeout(150);
const mask = (page) => page.evaluate(() => window.lastMask);

server.listen(0, async () => {
  const url = `http://localhost:${server.address().port}/`;
  const browser = await chromium.launch({executablePath: process.env.MATNES_CHROMIUM || undefined,
                                         args: ['--use-gl=swiftshader', '--enable-unsafe-swiftshader']});
  try {
    // Portrait phone.
    const portrait = await phone(browser, 412, 915);
    const page = portrait.page;
    await page.goto(url);
    await watchButtons(page);
    check(await page.locator('#touch-controls').isVisible(), 'touch controls shown on a touch screen');
    const canvas = await page.locator('#screen').boundingBox(), pad = await page.locator('.touch-dpad').boundingBox();
    check(pad.y >= canvas.y + canvas.height, 'portrait: controls under the picture');
    await page.waitForTimeout(500);
    await page.screenshot({path: `${out}/touch-portrait.png`});

    const cdp = await portrait.context.newCDPSession(page);
    const right = await centre(page, '.touch-dpad .right'), upRight = await centre(page, '.touch-dpad', 0.92, 0.08);
    const up = await centre(page, '.touch-dpad .up'), aButton = await centre(page, '.touch-round[data-mask="1"]');
    const bButton = await centre(page, '.touch-round[data-mask="2"]');
    await touches(cdp, 'touchStart', [right]); await settle(page);
    check(await mask(page) === RIGHT, 'D-pad right');
    await touches(cdp, 'touchMove', [upRight]); await settle(page);
    check(await mask(page) === (UP | RIGHT), 'sliding to the up-right diagonal');
    await touches(cdp, 'touchMove', [up]); await settle(page);
    check(await mask(page) === UP, 'sliding on to up');
    await touches(cdp, 'touchStart', [up, aButton]); await settle(page);
    check(await mask(page) === (UP | A), 'second finger on A while holding up');
    await touches(cdp, 'touchMove', [up, bButton]); await settle(page);
    check(await mask(page) === (UP | B), 'sliding the second finger from A to B');
    check(await page.locator('.touch-dpad .up.on').count() === 1 && await page.locator('.touch-round.on').count() === 1,
          'pressed parts are highlighted');
    await touches(cdp, 'touchEnd', []); await settle(page);
    check(await mask(page) === 0, 'lifting both fingers releases everything');
    const start = await centre(page, '.touch-small[data-mask="8"]');
    await touches(cdp, 'touchStart', [start]); await settle(page);
    check(await mask(page) === START, 'Start');
    await touches(cdp, 'touchEnd', []); await settle(page);

    // Size setting (saved) makes the D-pad bigger.
    await page.evaluate(() => localStorage.setItem('matnes-touch', JSON.stringify({size: 140})));
    await page.reload();
    await page.waitForSelector('#touch-controls:not([hidden])');
    const bigger = await page.locator('.touch-dpad').boundingBox();
    check(bigger.width > pad.width * 1.3, `size setting: D-pad ${pad.width.toFixed(0)} -> ${bigger.width.toFixed(0)} px`);
    await page.evaluate(() => localStorage.removeItem('matnes-touch'));

    // Installable web app.
    const manifest = await page.evaluate(async () => (await fetch(document.querySelector('link[rel=manifest]').href)).json());
    check(manifest.name === 'matnes' && manifest.display === 'fullscreen' && manifest.icons.length === 3, 'manifest');
    const worker = await page.evaluate(async () => {
      const registration = await navigator.serviceWorker.ready;
      return registration.active ? registration.active.scriptURL : null;
    });
    check(!!worker && worker.endsWith('/sw.js'), 'service worker active');
    await page.reload(); // Now controlled by the worker.
    await page.waitForTimeout(1500);
    check(await page.evaluate(() => !!navigator.serviceWorker.controller), 'page controlled by the service worker');
    await portrait.context.setOffline(true);
    await page.reload();
    await watchButtons(page);
    check(await page.locator('#screen').isVisible(), 'starts offline from the cache (game running)');
    await portrait.context.setOffline(false);
    // A new build: the waiting worker is offered, not switched in under the game.
    swSuffix = '-next';
    await page.evaluate(async () => (await navigator.serviceWorker.getRegistration()).update());
    await page.waitForSelector('#update-banner:not([hidden])', {timeout: 15000}).catch(() => {});
    check(await page.locator('#update-banner').isVisible(), 'update prompt for a new version');
    await page.screenshot({path: `${out}/touch-update.png`});
    await Promise.all([page.waitForNavigation({timeout: 15000}).catch(() => null), page.click('#update-reload')]);
    await page.waitForTimeout(1500);
    const version = await page.evaluate(async () => {
      const keys = await caches.keys();
      return keys.join(',');
    });
    check(/-next$/.test(version) && !version.includes(','), `reload switches to the new version's cache only (${version})`);
    swSuffix = '';
    check(portrait.errors.length === 0, 'no page errors (portrait): ' + portrait.errors.join(' | '));
    await portrait.context.close();

    // Landscape phone: controls on either side of a centred picture.
    const landscape = await phone(browser, 915, 412);
    await landscape.page.goto(url);
    await watchButtons(landscape.page);
    await landscape.page.waitForTimeout(500);
    const screen = await landscape.page.locator('#screen').boundingBox();
    const left = await landscape.page.locator('.touch-dpad').boundingBox();
    const ab = await landscape.page.locator('.touch-ab').boundingBox();
    check(left.x + left.width <= screen.x && ab.x >= screen.x + screen.width, 'landscape: D-pad left and A/B right of the picture');
    check(screen.y + screen.height <= 412, 'landscape: the picture fits the height');
    check(Math.abs((screen.x + screen.width / 2) - 915 / 2) < 30, 'landscape: the picture is centred');
    await landscape.page.screenshot({path: `${out}/touch-landscape.png`});
    check(landscape.errors.length === 0, 'no page errors (landscape): ' + landscape.errors.join(' | '));
    await landscape.context.close();

    // Desktop: no touch controls unless chosen.
    const desktop = await browser.newContext({viewport: {width: 1280, height: 900}});
    const desk = await desktop.newPage();
    await desk.goto(url);
    await desk.waitForTimeout(1500);
    check(!(await desk.locator('#touch-controls').isVisible()), 'desktop: touch controls hidden by default');
    await desktop.close();
  } catch (error) {
    fail(error.stack || String(error));
  }
  await browser.close();
  server.close();
  console.log(failed ? 'web touch check FAILED' : 'web touch check passed');
  process.exitCode = failed ? 1 : 0;
});
