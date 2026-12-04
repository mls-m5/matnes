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
// Roadmap F: measured display rate, speed factor and emulation cost.
let displayInterval = 1 / 60;
let lastFrameTime = 0;
let emulateMs = 0;
let lastPicture = 0;
let lastPictureTime = 0;
let speedFactor = 1;
let currentRom = null; // {name, bytes, crc}; stays in the page.

const regionChoice = () => ({auto: 0, "60hz": 1, "pal-locked": 2, pal: 3, profile: 4}[regionSelect.value] ?? 0);
const modeLabels = {1: "60 Hz NTSC", 2: "PAL låst", 3: "exakt PAL", 4: "profil"};

const stateControls = ["save-slot", "load-slot", "download-slot", "upload-slot", "rewind", "record", "play-recording"];

function updateControls() {
    example.disabled = fileInput.disabled = regionSelect.disabled = !wasm || busy;
    for (const id of stateControls) byId(id).disabled = !running;
    byId("record").textContent = wasm && wasm._matnes_recording() ? "Stoppa inspelning och ladda ned" : "Spela in";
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
    const mode = modeLabels[wasm._matnes_mode()] ?? "";
    screenStatus.textContent = `${region}-maskin (${mode}) ${rate} bilder/s · skärm ${(1 / displayInterval).toFixed(1)} Hz · ` +
        `fart ${speedFactor.toFixed(3)} · emulering ${emulateMs.toFixed(2)} ms · bild ${wasm._matnes_picture_number()}` +
        (paused ? " (pausad)" : "");
}

// Region choice per game (PRG+CHR CRC) in localStorage; falls back to the select.
function savedChoice(crc) {
    try {
        return localStorage.getItem("matnes-region-" + crc);
    } catch (error) {
        return null;
    }
}
function saveChoice(crc, value) {
    try {
        localStorage.setItem("matnes-region-" + crc, value);
    } catch (error) {
        // Private mode: the choice just is not remembered.
    }
}

// ---- E4 audio: WebAudio after the first user gesture ---------------------
let audioContext = null;
let audioNext = 0;          // Context time where the next block starts.
let audioScratch = 0;       // WASM heap buffer for samples.
let audioScratchSize = 0;
const audioLatency = 0.05;  // Seconds kept queued.

function startAudio() {
    if (audioContext || !wasm) return;
    try {
        audioContext = new AudioContext({latencyHint: "interactive"});
    } catch (error) {
        return; // No audio: emulation runs silently.
    }
    wasm._matnes_set_audio_rate(Math.round(audioContext.sampleRate));
}
window.addEventListener("pointerdown", startAudio);
window.addEventListener("keydown", startAudio);

function pumpAudio() {
    if (!audioContext || !running) return;
    if (audioContext.state === "suspended") audioContext.resume();
    const rate = audioContext.sampleRate;
    const now = audioContext.currentTime;
    if (audioNext < now + 0.005) audioNext = now + audioLatency; // Start or recover after a gap.
    const queued = Math.round((audioNext - now) * rate);
    wasm._matnes_set_audio_backlog(queued, Math.round(audioLatency * rate));
    const count = wasm._matnes_audio_available();
    if (count === 0) return;
    if (count > audioScratchSize) {
        if (audioScratch) wasm._free(audioScratch);
        audioScratch = wasm._malloc(count * 4);
        audioScratchSize = count;
    }
    wasm._matnes_read_audio(audioScratch, count);
    const samples = new Float32Array(wasm.HEAPU8.buffer, audioScratch, count);
    const buffer = audioContext.createBuffer(1, count, rate);
    buffer.copyToChannel(samples, 0);
    const source = audioContext.createBufferSource();
    source.buffer = buffer;
    source.connect(audioContext.destination);
    source.start(audioNext);
    audioNext += count / rate;
}

function flushAudio() {
    audioNext = 0; // Already scheduled blocks finish; nothing old is queued after this.
}

// ---- ST3: slots, rewind and recordings ------------------------------------
const slot = () => Number(byId("slot").value);

function download(name, bytes, type) {
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([bytes], {type}));
    link.download = name;
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 1000);
}

async function withHeap(file, use) {
    const bytes = new Uint8Array(await file.arrayBuffer());
    const address = wasm._malloc(Math.max(1, bytes.length));
    try {
        wasm.HEAPU8.set(bytes, address);
        return use(address, bytes.length);
    } finally {
        wasm._free(address);
    }
}

byId("save-slot").addEventListener("click", () => {
    status.textContent = wasm._matnes_save_slot(slot()) ? `Sparat på plats ${slot()}.` : "Kunde inte spara.";
});
byId("load-slot").addEventListener("click", () => {
    flushAudio();
    status.textContent = wasm._matnes_load_slot(slot()) ? `Laddade plats ${slot()}.` : `Plats ${slot()} är tom.`;
    debugDirty = true;
});
byId("download-slot").addEventListener("click", () => {
    const size = wasm._matnes_slot_size(slot());
    if (!size) {
        status.textContent = `Plats ${slot()} är tom.`;
        return;
    }
    download(`matnes-plats${slot()}.mnss`, wasm.HEAPU8.slice(wasm._matnes_slot_data(slot()),
                                                             wasm._matnes_slot_data(slot()) + size),
             "application/octet-stream");
});
byId("upload-slot").addEventListener("change", async (event) => {
    const file = event.target.files[0];
    event.target.value = "";
    if (!file) return;
    flushAudio();
    const ok = await withHeap(file, (address, length) => wasm._matnes_import_slot(slot(), address, length));
    status.textContent = ok ? `Laddade ${file.name} på plats ${slot()}.`
                            : "Tillståndet passar inte: " + wasm.UTF8ToString(wasm._matnes_error());
    debugDirty = true;
});
let rewindTimer = null;
function stopRewind() {
    if (rewindTimer === null) return;
    clearInterval(rewindTimer);
    rewindTimer = null;
    setPaused(false);
}
byId("rewind").addEventListener("pointerdown", () => {
    if (!running || rewindTimer !== null) return;
    setPaused(true);
    const step = () => {
        status.textContent = wasm._matnes_rewind_step() ? "Spolar tillbaka…" : "Inget äldre tillstånd.";
        debugDirty = true;
    };
    step();
    rewindTimer = setInterval(step, 160);
});
for (const type of ["pointerup", "pointerleave", "pointercancel"]) byId("rewind").addEventListener(type, stopRewind);
byId("record").addEventListener("click", () => {
    if (wasm._matnes_recording()) {
        const text = wasm.UTF8ToString(wasm._matnes_stop_recording());
        download("matnes-inspelning.mnr", text, "text/plain");
        status.textContent = "Inspelningen laddades ned.";
    } else {
        status.textContent = wasm._matnes_start_recording() ? "Spelar in…" : "Kunde inte börja spela in.";
    }
    updateControls();
});
byId("play-recording").addEventListener("change", async (event) => {
    const file = event.target.files[0];
    event.target.value = "";
    if (!file) return;
    flushAudio();
    const ok = await withHeap(file, (address, length) => wasm._matnes_play_recording(address, length));
    status.textContent = ok ? "Spelar upp " + file.name + "."
                            : "Inspelningen passar inte: " + wasm.UTF8ToString(wasm._matnes_error());
});

// ---- DBG2 side panel ---------------------------------------------------
const debugPanel = byId("debug");
const debugToggle = byId("debug-toggle");
let debugDirty = true;
let lastDebug = 0;

function showText(id, pointer) {
    byId(id).textContent = wasm.UTF8ToString(pointer);
}

function showImage(id, which, param = 0) {
    const pointer = wasm._matnes_debug_image(which, param);
    const width = wasm._matnes_debug_image_width(), height = wasm._matnes_debug_image_height();
    if (!width || !height) return;
    const canvas = byId(id);
    canvas.width = width;
    canvas.height = height;
    const pixels = new Uint8ClampedArray(wasm.HEAPU8.buffer, pointer, width * height * 4);
    canvas.getContext("2d").putImageData(new ImageData(new Uint8ClampedArray(pixels), width, height), 0, 0);
}

function refreshDebug() {
    debugDirty = false;
    if (debugPanel.hidden || !running) return;
    showText("dbg-cpu", wasm._matnes_debug_text(0));
    showText("dbg-ppu", wasm._matnes_debug_text(1));
    showText("dbg-oam", wasm._matnes_debug_text(2));
    showText("dbg-mapper", wasm._matnes_debug_text(3));
    showText("dbg-apu", wasm._matnes_debug_text(4));
    showText("dbg-ram", wasm._matnes_debug_text(5));
    showText("dbg-port", wasm._matnes_debug_text(6));
    showText("search-results", wasm._matnes_search_results());
    showImage("dbg-palette", 2);
    showImage("dbg-patterns", 0, Number(byId("dbg-pattern-palette").value));
    showImage("dbg-nametables", 1);
}

function setPaused(value) {
    paused = value;
    flushAudio();
    wasm._matnes_set_paused(paused ? 1 : 0); // Also releases held buttons.
    held = 0;
    updateControls();
    describe();
    debugDirty = true;
}

debugToggle.addEventListener("change", () => {
    debugPanel.hidden = !debugToggle.checked;
    if (wasm) wasm._matnes_set_debugging(debugToggle.checked ? 1 : 0);
    debugDirty = true;
});
byId("dbg-pause").addEventListener("click", () => running && setPaused(true));
byId("dbg-continue").addEventListener("click", () => running && setPaused(false));
byId("dbg-step").addEventListener("click", () => {
    if (!running) return;
    setPaused(true);
    if (!wasm._matnes_step_instruction()) running = false;
    debugDirty = true;
});
byId("dbg-picture").addEventListener("click", () => {
    if (!running) return;
    setPaused(true);
    if (wasm._matnes_step_pictures(1) !== 1) running = false;
    debugDirty = true;
});
byId("dbg-pattern-palette").addEventListener("change", () => { debugDirty = true; });
byId("search-start").addEventListener("click", () => {
    status.textContent = "RAM-sökning: " + wasm._matnes_search_start() + " kandidater.";
    debugDirty = true;
});
byId("search-filter").addEventListener("click", () => {
    const count = wasm._matnes_search_filter(Number(byId("search-kind").value),
                                             Number(byId("search-value").value) & 0xff);
    status.textContent = "RAM-sökning: " + count + " kandidater kvar.";
    debugDirty = true;
});
byId("lock").addEventListener("click", () => {
    const address = parseInt(byId("lock-address").value, 16), value = parseInt(byId("lock-value").value, 16);
    if (Number.isNaN(address) || Number.isNaN(value)) return;
    wasm._matnes_lock(address & 0x7ff, value & 0xff);
    debugDirty = true;
});
byId("unlock").addEventListener("click", () => {
    const address = parseInt(byId("lock-address").value, 16);
    if (!Number.isNaN(address)) wasm._matnes_unlock(address & 0x7ff);
    debugDirty = true;
});

function frame(timestamp) {
    requestAnimationFrame(frame);
    if (!wasm) return;
    const before = performance.now();
    const result = wasm._matnes_frame(timestamp / 1000);
    emulateMs += 0.05 * (performance.now() - before - emulateMs);
    if (lastFrameTime) {
        const interval = (timestamp - lastFrameTime) / 1000;
        if (interval > 0.002 && interval < 0.1) displayInterval += 0.05 * (interval - displayInterval);
    }
    lastFrameTime = timestamp;
    if (running && timestamp - lastPictureTime >= 1000) {
        const picture = wasm._matnes_picture_number();
        if (lastPictureTime && picture >= lastPicture) {
            speedFactor = (picture - lastPicture) / ((timestamp - lastPictureTime) / 1000) /
                wasm._matnes_pictures_per_second();
        }
        lastPicture = picture;
        lastPictureTime = timestamp;
    }
    pumpAudio();
    // Views only read; refresh a few times per second, or at once after a step.
    if (!debugPanel.hidden && (debugDirty || (!paused && timestamp - lastDebug > 250))) {
        lastDebug = timestamp;
        refreshDebug();
    }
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
    flushAudio();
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
    currentRom = null;
    lastPictureTime = 0;
    wasm._matnes_load_demo(0);
    started("demon (egen CC0-ROM)");
    wasm._matnes_set_debugging(debugToggle.checked ? 1 : 0);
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
        startRomBytes(name, bytes, true);
        wasm._matnes_set_debugging(debugToggle.checked ? 1 : 0);
    } catch (error) {
        status.textContent = "Kunde inte öppna " + name + ": " + error.message;
    } finally {
        busy = false;
        updateControls();
    }
}

// Loads ROM bytes with the per-game choice (or the select for a new game).
function startRomBytes(name, bytes, preferSaved) {
    const address = wasm._malloc(bytes.length);
    if (!address) throw new Error("Inte tillräckligt med minne.");
    try {
        wasm.HEAPU8.set(bytes, address);
        const crc = wasm._matnes_rom_crc(address, bytes.length);
        const saved = crc >= 0 && preferSaved ? savedChoice(crc) : null;
        if (saved) regionSelect.value = saved;
        if (crc >= 0) saveChoice(crc, regionSelect.value);
        currentRom = {name, bytes, crc};
        wasm._matnes_load(address, bytes.length, regionChoice());
    } finally {
        wasm._free(address);
    }
    lastPictureTime = 0;
    started(name);
}

// Changing the picture rate restarts the running game in the new mode (the
// region is part of every savestate) and remembers it for that game.
regionSelect.addEventListener("change", () => {
    if (!currentRom || busy) return;
    wasm._matnes_unload();
    startRomBytes(currentRom.name, currentRom.bytes, false);
    wasm._matnes_set_debugging(debugToggle.checked ? 1 : 0);
});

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

pauseButton.addEventListener("click", () => setPaused(!paused));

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
    byId("version").textContent = wasm.UTF8ToString(wasm._matnes_version());
    new ResizeObserver(resizeScreen).observe(screenCanvas);
    window.addEventListener("resize", resizeScreen);
    resizeScreen();
    startDemo(); // WEBBDEMO: an own program starts at once.
    requestAnimationFrame(frame);
}

init();
