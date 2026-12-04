"use strict";

// Browser I/O only: time, keys, ROM bytes and canvas size go to the C++
// session, which emulates and draws. ROM files never leave the browser.

const byId = (id) => document.getElementById(id);
const screenCanvas = byId("screen");
const screenStatus = byId("screen-status");
const example = byId("example");
const fileInput = byId("rom");
const pauseButton = byId("pause");
const resetButton = byId("reset");
const status = byId("status");
const regionSelect = byId("region");
const maxRomSize = 8 * 1024 * 1024;

const buttons = {a: 0x01, b: 0x02, select: 0x04, start: 0x08, up: 0x10, down: 0x20, left: 0x40, right: 0x80};
const keyMap = {
    KeyX: buttons.a, KeyZ: buttons.b, Backspace: buttons.select, ShiftRight: buttons.select,
    Enter: buttons.start, ArrowUp: buttons.up, ArrowDown: buttons.down, ArrowLeft: buttons.left,
    ArrowRight: buttons.right,
};

let wasm;
let busy = false;
let running = false;
let paused = false;
let held = 0;
let lastStatus = 0;

const regionChoice = () => ({"60hz": 0, pal: 1, profile: 2}[regionSelect.value] ?? 0);

function updateControls() {
    example.disabled = fileInput.disabled = regionSelect.disabled = !wasm || busy;
    pauseButton.disabled = resetButton.disabled = !running;
    pauseButton.textContent = paused ? "Fortsätt" : "Pausa";
}

function setButtons(mask) {
    held = mask;
    if (wasm) wasm._matnes_set_buttons(0, held);
}

function describe() {
    if (!running) return;
    const region = wasm._matnes_region() === 1 ? "PAL" : "NTSC";
    const rate = wasm._matnes_pictures_per_second().toFixed(2);
    screenStatus.textContent = `${region}-maskin, ${rate} bilder/s, bild ${wasm._matnes_picture_number()}` +
        (paused ? " (pausad)" : "");
}

function frame(timestamp) {
    requestAnimationFrame(frame);
    if (!wasm) return;
    const result = wasm._matnes_frame(timestamp / 1000);
    if (result < 0) {
        running = false;
        status.textContent = "Emuleringen stannade: " + wasm.UTF8ToString(wasm._matnes_error());
        updateControls();
    }
    if (timestamp - lastStatus > 500) {
        lastStatus = timestamp;
        describe();
    }
}

function started(name) {
    running = wasm._matnes_loaded() === 1;
    paused = false;
    setButtons(0);
    status.textContent = running
        ? "Kör " + name + ": " + wasm.UTF8ToString(wasm._matnes_description())
        : "Kunde inte starta " + name + ": " + wasm.UTF8ToString(wasm._matnes_error());
    updateControls();
    screenCanvas.focus();
}

function startDemo() {
    wasm._matnes_load_demo(0);
    started("demon (egen CC0-ROM)");
}

async function loadRom(name, readBytes) {
    if (busy) return;
    busy = true;
    running = false;
    wasm._matnes_unload(); // Old machine, pictures and input go away before reading.
    updateControls();
    status.textContent = "Läser " + name + "…";
    try {
        const bytes = new Uint8Array(await readBytes());
        if (bytes.length < 16 || bytes.length > maxRomSize) throw new Error("Ogiltig ROM-storlek (max 8 MiB).");
        const address = wasm._malloc(bytes.length);
        if (!address) throw new Error("Inte tillräckligt med minne.");
        try {
            wasm.HEAPU8.set(bytes, address);
            wasm._matnes_load(address, bytes.length, regionChoice());
        } finally {
            wasm._free(address);
        }
        started(name);
    } catch (error) {
        status.textContent = "Kunde inte öppna " + name + ": " + error.message;
    } finally {
        busy = false;
        updateControls();
    }
}

example.addEventListener("click", () => startDemo());

fileInput.addEventListener("change", () => {
    const file = fileInput.files[0];
    if (!file) return;
    fileInput.value = "";
    loadRom(file.name, () => {
        if (file.size > maxRomSize) throw new Error("Filen är större än 8 MiB.");
        return file.arrayBuffer();
    });
});

pauseButton.addEventListener("click", () => {
    paused = !paused;
    wasm._matnes_set_paused(paused ? 1 : 0); // Also releases held buttons.
    held = 0;
    updateControls();
    describe();
});

resetButton.addEventListener("click", () => {
    wasm._matnes_reset();
    screenCanvas.focus();
});

window.addEventListener("keydown", (event) => {
    const bit = keyMap[event.code];
    if (!bit || !running) return;
    if (event.target instanceof HTMLInputElement || event.target instanceof HTMLSelectElement) return;
    event.preventDefault();
    setButtons(held | bit);
});
window.addEventListener("keyup", (event) => {
    const bit = keyMap[event.code];
    if (!bit) return;
    setButtons(held & ~bit);
});
// No stuck buttons when the page loses focus or is hidden.
window.addEventListener("blur", () => setButtons(0));
document.addEventListener("visibilitychange", () => {
    if (document.hidden) setButtons(0);
});

function resizeScreen() {
    const bounds = screenCanvas.getBoundingClientRect();
    const ratio = window.devicePixelRatio || 1;
    const error = wasm._matnes_draw_screen(Math.round(bounds.width * ratio), Math.round(bounds.height * ratio));
    if (error) screenStatus.textContent = "Bilden kunde inte visas: " + wasm.UTF8ToString(error);
}

async function init() {
    try {
        wasm = await createMatnes();
    } catch (error) {
        status.textContent = "WebAssembly kunde inte starta: " + error.message;
        return;
    }
    new ResizeObserver(resizeScreen).observe(screenCanvas);
    window.addEventListener("resize", resizeScreen);
    resizeScreen();
    startDemo(); // WEBBDEMO: an own program starts at once.
    requestAnimationFrame(frame);
}

init();
