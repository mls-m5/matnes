"use strict";

// Browser I/O only: time, keys, ROM bytes and canvas size go to the C++
// session, which emulates and draws. ROM files never leave the browser.

const byId = (id) => document.getElementById(id);
const screenCanvas = byId("screen");
const screenStatus = byId("screen-status");
const programList = byId("program-list");
const programAbout = byId("program-about");
let programButtons = [];
let currentProgram = -1; // Index in the WEBBDEMO menu, -1 for an own file.
const fileInput = byId("rom");
const pauseButton = byId("pause");
const resetButton = byId("reset");
const status = byId("status");
const regionSelect = byId("region");
const dropZone = byId("drop-zone");
const drawer = byId("drawer");
const menuButton = byId("menu-button");
const maxRomSize = 8 * 1024 * 1024;   // Unpacked .nes.
const maxFileSize = 64 * 1024 * 1024; // A .zip as read from disk.

// ---- Input: keyboard and gamepads, two players, rebindable --------------
// NES button order = mask bits: A, B, Select, Start, Up, Down, Left, Right.
const buttonLabels = ["A", "B", "Select", "Start", "Up", "Down", "Left", "Right"];
// Same layout as the native frontend: WASD + arrows, K = A, J = B for player 1,
// the keypad for player 2. F is fullscreen and never a NES button.
function defaultBindings() {
    return {players: [
        {keys: ["KeyK", "KeyJ", "Backspace", "Enter", "KeyW", "KeyS", "KeyA", "KeyD"],
         alt: [null, null, "ShiftRight", null, "ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight"],
         pad: null},
        {keys: ["Numpad3", "Numpad1", "NumpadSubtract", "NumpadEnter", "Numpad8", "Numpad2", "Numpad4", "Numpad6"],
         alt: [null, null, null, null, null, null, null, null],
         pad: null},
    ]};
}
const reservedCodes = new Set(["KeyF", "Escape", "Tab"]);
function loadBindings() {
    try {
        const stored = JSON.parse(localStorage.getItem("matnes-bindings"));
        if (stored && Array.isArray(stored.players) && stored.players.length === 2) return stored;
    } catch (error) {
        // Fall through to the defaults.
    }
    return defaultBindings();
}
function saveBindings() {
    try {
        localStorage.setItem("matnes-bindings", JSON.stringify(bindings));
    } catch (error) {
        // Private mode: not remembered.
    }
}
let bindings = loadBindings();
const pressed = new Set();  // Keyboard codes held now.
let capture = null;         // {player, kind: "key" | "alt" | "pad", button, baseline}

function gamepads() {
    const list = navigator.getGamepads ? Array.from(navigator.getGamepads()) : [];
    return list.filter(Boolean).sort((a, b) => a.index - b.index);
}
// Known gamepads (mapping "standard"): bottom face = NES B, right = NES A.
function standardPadMask(pad) {
    const b = (i) => pad.buttons[i] && pad.buttons[i].pressed;
    const ax = (i) => pad.axes[i] || 0;
    let mask = 0;
    if (b(1)) mask |= 0x01;
    if (b(0)) mask |= 0x02;
    if (b(8)) mask |= 0x04;
    if (b(9)) mask |= 0x08;
    if (b(12) || ax(1) < -0.5) mask |= 0x10;
    if (b(13) || ax(1) > 0.5) mask |= 0x20;
    if (b(14) || ax(0) < -0.5) mask |= 0x40;
    if (b(15) || ax(0) > 0.5) mask |= 0x80;
    return mask;
}
function padInputHeld(pad, input) {
    if (!input) return false;
    if (input.type === "button") return !!(pad.buttons[input.index] && pad.buttons[input.index].pressed);
    const value = pad.axes[input.index] || 0;
    return input.dir > 0 ? value > 0.5 : value < -0.5;
}
function playerMask(player, pad) {
    const b = bindings.players[player];
    let mask = 0;
    for (let i = 0; i < 8; ++i) {
        if (pressed.has(b.keys[i]) || (b.alt[i] && pressed.has(b.alt[i]))) mask |= 1 << i;
        if (pad && b.pad && padInputHeld(pad, b.pad[i])) mask |= 1 << i;
    }
    if (pad && !b.pad) mask |= standardPadMask(pad);
    if (player === 0 && window.matnesTouch) mask |= window.matnesTouch.mask(); // On-screen controls (touch.js).
    return mask;
}
// The first new button press or stick push since the capture started.
function padInputs(pad) {
    const inputs = [];
    pad.buttons.forEach((button, index) => { if (button.pressed) inputs.push({type: "button", index}); });
    pad.axes.forEach((value, index) => {
        if (Math.abs(value) > 0.6) inputs.push({type: "axis", index, dir: value > 0 ? 1 : -1});
    });
    return inputs;
}
const sameInput = (a, b) => a && b && a.type === b.type && a.index === b.index && (a.dir || 0) === (b.dir || 0);
function pollInput() {
    const pads = gamepads();
    if (capture && capture.kind === "pad") {
        for (const pad of pads) {
            const fresh = padInputs(pad).find((input) => !capture.baseline.some((old) => sameInput(old, input)));
            if (!fresh) continue;
            const player = bindings.players[capture.player];
            if (!player.pad) player.pad = standardLayout();
            player.pad = player.pad.map((input) => (sameInput(input, fresh) ? null : input));
            player.pad[capture.button] = fresh;
            finishCapture("Button saved.");
            break;
        }
        if (capture) capture.baseline = pads.flatMap(padInputs);
    }
    if (!wasm || !running || paused) return;
    for (let player = 0; player < 2; ++player) wasm._matnes_set_buttons(player, playerMask(player, pads[player]));
}
// The standard layout as explicit inputs, as the start of a custom gamepad layout.
function standardLayout() {
    return [{type: "button", index: 1}, {type: "button", index: 0}, {type: "button", index: 8},
            {type: "button", index: 9}, {type: "button", index: 12}, {type: "button", index: 13},
            {type: "button", index: 14}, {type: "button", index: 15}];
}
function inputName(input) {
    if (!input) return "–";
    return input.type === "button" ? "Button " + input.index : "Stick " + input.index + (input.dir > 0 ? "+" : "−");
}
const keyName = (code) => (code ? code.replace(/^Key/, "").replace(/^Digit/, "").replace(/^Numpad/, "Num ") : "–");

function renderBindings() {
    const player = Number(byId("binding-player").value);
    const b = bindings.players[player];
    const body = byId("bindings").tBodies[0];
    body.textContent = "";
    for (let i = 0; i < 8; ++i) {
        const row = body.insertRow();
        row.insertCell().textContent = buttonLabels[i];
        for (const kind of ["key", "alt", "pad"]) {
            const cell = document.createElement("button");
            cell.type = "button";
            cell.className = "cell";
            const active = capture && capture.player === player && capture.button === i && capture.kind === kind;
            if (active) cell.classList.add("capturing");
            cell.textContent = active ? (kind === "pad" ? "Press a button…" : "Press a key…")
                : kind === "pad" ? (b.pad ? inputName(b.pad[i]) : "Standard")
                : keyName(kind === "key" ? b.keys[i] : b.alt[i]);
            cell.addEventListener("click", () => {
                capture = {player, kind, button: i, baseline: gamepads().flatMap(padInputs)};
                renderBindings();
            });
            row.insertCell().appendChild(cell);
        }
    }
}
function finishCapture(message) {
    capture = null;
    saveBindings();
    renderBindings();
    byId("binding-help").textContent = message;
}
function captureKey(code) {
    if (code === "Escape") return finishCapture("Cancelled.");
    if (reservedCodes.has(code)) {
        byId("binding-help").textContent = code + " is reserved (fullscreen/menu). Choose another key.";
        return;
    }
    // A key belongs to one NES button: clear it everywhere first.
    for (const p of bindings.players) {
        p.keys = p.keys.map((c) => (c === code ? null : c));
        p.alt = p.alt.map((c) => (c === code ? null : c));
    }
    bindings.players[capture.player][capture.kind === "key" ? "keys" : "alt"][capture.button] = code;
    finishCapture("Key saved.");
}

let wasm;
let busy = false;
let running = false;
let paused = false;
let lastStatus = 0;
// Roadmap F: measured display rate, speed factor and emulation cost.
let displayInterval = 1 / 60;
let lastFrameTime = 0;
let emulateMs = 0;
let lastPicture = 0;
let lastPictureTime = 0;
let speedFactor = 1;
let currentRom = null; // {name, bytes, crc}; stays in the page.
let slowSeconds = 0;

const regionChoice = () => ({auto: 0, "60hz": 1, "pal-locked": 2, pal: 3, profile: 4}[regionSelect.value] ?? 0);
const modeLabels = {1: "60 Hz NTSC", 2: "PAL locked", 3: "exact PAL", 4: "profile"};

const stateControls = ["save-slot", "load-slot", "download-slot", "upload-slot", "rewind", "record", "play-recording",
                       "export-sav", "import-sav"];

function updateControls() {
    fileInput.disabled = regionSelect.disabled = dropZone.disabled = !wasm || busy;
    for (const button of byId("rom-list").querySelectorAll("button")) button.disabled = !wasm || busy;
    for (const button of programButtons) button.disabled = !wasm || busy;
    for (const id of stateControls) byId(id).disabled = !running;
    byId("record").textContent = wasm && wasm._matnes_recording() ? "Stop recording and download" : "Record";
    pauseButton.disabled = resetButton.disabled = !running;
    pauseButton.textContent = paused ? "Continue" : "Pause";
}

// Releases everything (load, pause, lost focus): the next poll sets it again.
function setButtons(mask) {
    if (mask === 0) pressed.clear();
    if (wasm) {
        wasm._matnes_set_buttons(0, mask);
        wasm._matnes_set_buttons(1, 0);
    }
}

function describe() {
    if (!running) return;
    const region = wasm._matnes_region() === 1 ? "PAL" : "NTSC";
    const rate = wasm._matnes_pictures_per_second().toFixed(2);
    const mode = modeLabels[wasm._matnes_mode()] ?? "";
    const perRefresh = wasm._matnes_pictures_per_refresh();
    const slowDisplay = perRefresh >= 1.5
        ? ` (${perRefresh.toFixed(0)} pictures per refresh${wasm._matnes_blending() ? ", blended" : ""})` : "";
    screenStatus.textContent = `${region} machine (${mode}) ${rate} pictures/s · display ${(1 / displayInterval).toFixed(1)} Hz${slowDisplay} · ` +
        `speed ${speedFactor.toFixed(3)} · emulation ${emulateMs.toFixed(2)} ms · picture ${wasm._matnes_picture_number()}` +
        (paused ? " (paused)" : "");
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
    if (!audioContext || !running || pausedByHiding) return; // Hidden: stay suspended.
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
    status.textContent = wasm._matnes_save_slot(slot()) ? `Saved in slot ${slot()}.` : "Could not save.";
});
byId("load-slot").addEventListener("click", () => {
    flushAudio();
    status.textContent = wasm._matnes_load_slot(slot()) ? `Loaded slot ${slot()}.` : `Slot ${slot()} is empty.`;
    debugDirty = true;
});
byId("download-slot").addEventListener("click", () => {
    const size = wasm._matnes_slot_size(slot());
    if (!size) {
        status.textContent = `Slot ${slot()} is empty.`;
        return;
    }
    download(`matnes-slot${slot()}.mnss`, wasm.HEAPU8.slice(wasm._matnes_slot_data(slot()),
                                                             wasm._matnes_slot_data(slot()) + size),
             "application/octet-stream");
});
byId("upload-slot").addEventListener("change", async (event) => {
    const file = event.target.files[0];
    event.target.value = "";
    if (!file) return;
    flushAudio();
    const ok = await withHeap(file, (address, length) => wasm._matnes_import_slot(slot(), address, length));
    status.textContent = ok ? `Loaded ${file.name} into slot ${slot()}.`
                            : "The state does not fit: " + wasm.UTF8ToString(wasm._matnes_error());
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
        status.textContent = wasm._matnes_rewind_step() ? "Rewinding…" : "No older state.";
        debugDirty = true;
    };
    step();
    rewindTimer = setInterval(step, 160);
});
for (const type of ["pointerup", "pointerleave", "pointercancel"]) byId("rewind").addEventListener(type, stopRewind);
byId("record").addEventListener("click", () => {
    if (wasm._matnes_recording()) {
        const text = wasm.UTF8ToString(wasm._matnes_stop_recording());
        download("matnes-recording.mnr", text, "text/plain");
        status.textContent = "The recording was downloaded.";
    } else {
        status.textContent = wasm._matnes_start_recording() ? "Recording…" : "Could not start recording.";
    }
    updateControls();
});
// Battery save files (.sav) to move a game's save in or out of the browser.
byId("export-sav").addEventListener("click", () => {
    if (!running || !wasm._matnes_has_battery()) {
        status.textContent = "This game has no battery save.";
        return;
    }
    flushBattery();
    const bytes = saveCache.get(currentRom.crc);
    if (!bytes) {
        status.textContent = "The game has not saved anything yet.";
        return;
    }
    download(currentRom.name.replace(/\.(nes|zip)$/i, "").replace(/: /g, " - ") + ".sav", bytes, "application/octet-stream");
    status.textContent = "The battery save was downloaded.";
});
byId("import-sav").addEventListener("change", async (event) => {
    const file = event.target.files[0];
    event.target.value = "";
    if (!file || !running) return;
    if (!wasm._matnes_has_battery()) {
        status.textContent = "This game has no battery save.";
        return;
    }
    const bytes = new Uint8Array(await file.arrayBuffer());
    if (!withHeapBytes(bytes, (address, length) => wasm._matnes_load_battery(address, length))) {
        status.textContent = `${file.name} has ${bytes.length} bytes; this game's battery RAM has ${wasm._matnes_battery_size()}.`;
        return;
    }
    // Keep it, then restart the game so it reads the save like at power-on.
    const crc = currentRom.crc;
    saveCache.set(crc, bytes);
    await romStore("readwrite", (store) => store.put({crc, bytes, saved: Date.now()}), "saves").catch(() => {});
    wasm._matnes_reset();
    flushAudio();
    status.textContent = `Imported ${file.name}; the game was reset to read it.`;
});

byId("play-recording").addEventListener("change", async (event) => {
    const file = event.target.files[0];
    event.target.value = "";
    if (!file) return;
    flushAudio();
    const ok = await withHeap(file, (address, length) => wasm._matnes_play_recording(address, length));
    status.textContent = ok ? "Playing " + file.name + "."
                            : "The recording does not fit: " + wasm.UTF8ToString(wasm._matnes_error());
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
    status.textContent = "RAM search: " + wasm._matnes_search_start() + " candidates.";
    debugDirty = true;
});
byId("search-filter").addEventListener("click", () => {
    const count = wasm._matnes_search_filter(Number(byId("search-kind").value),
                                             Number(byId("search-value").value) & 0xff);
    status.textContent = "RAM search: " + count + " candidates left.";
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
    pollInput();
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
        // H: say so when the game does not run at full speed, and why: the
        // emulation itself (over its time per refresh) or the display.
        const refreshMs = displayInterval * 1000;
        const emulationSlow = emulateMs > 0.9 * refreshMs;
        slowSeconds = !paused && (speedFactor < 0.98 || emulationSlow) ? slowSeconds + 1 : 0;
        const warning = byId("warning");
        warning.hidden = slowSeconds < 2;
        if (!warning.hidden) {
            const hz = 1 / displayInterval;
            warning.textContent = emulationSlow
                ? `Emulation too slow: ${emulateMs.toFixed(1)} ms per refresh of ${refreshMs.toFixed(1)} ms, ` +
                  `speed ${speedFactor.toFixed(2)}`
                : hz < 45 ? `The display gives ${hz.toFixed(0)} Hz; set it to 60 Hz. Speed ${speedFactor.toFixed(2)}`
                : `The browser presents too slowly (${hz.toFixed(0)} Hz), speed ${speedFactor.toFixed(2)}`;
        }
    }
    pumpAudio();
    if (timestamp - lastBatteryFlush > 10000) { // Battery saves about every 10 s (only when changed).
        lastBatteryFlush = timestamp;
        flushBattery();
    }
    // Views only read; refresh a few times per second, or at once after a step.
    if (!debugPanel.hidden && (debugDirty || (!paused && timestamp - lastDebug > 250))) {
        lastDebug = timestamp;
        refreshDebug();
    }
    if (result < 0) {
        running = false;
        status.textContent = "The emulation stopped: " + wasm.UTF8ToString(wasm._matnes_error());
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
    if (running) {
        hideLoadError();
        status.textContent = "Playing " + name + ".";
        byId("rom-info").textContent = name + ": " + wasm.UTF8ToString(wasm._matnes_description());
    } else {
        showLoadError(name, wasm.UTF8ToString(wasm._matnes_error()));
    }
    updateControls();
    screenCanvas.focus();
}

// ---- A ROM that does not start says so on top of the screen ---------------
const mapperNames = {1: "MMC1", 2: "UxROM", 3: "CNROM", 4: "MMC3", 5: "MMC5", 7: "AxROM", 9: "MMC2", 10: "MMC4",
                     11: "Color Dreams", 19: "Namco 163", 24: "VRC6", 26: "VRC6", 66: "GxROM", 71: "Camerica",
                     85: "VRC7", 206: "Namco 108"};
function friendlyError(message) {
    return message.replace(/Unsupported mapper (\d+)/, (text, number) =>
        mapperNames[number] ? `${text} (${mapperNames[number]})` : text);
}
function showLoadError(name, message) {
    running = false;
    byId("load-error-title").textContent = "Could not start " + name;
    byId("load-error-text").textContent = friendlyError(message || "Unknown error.");
    byId("load-error").hidden = false;
    status.textContent = "Could not start " + name + ".";
    updateControls();
}
function hideLoadError() {
    byId("load-error").hidden = true;
}
byId("load-error-close").addEventListener("click", () => {
    hideLoadError();
    dropZone.focus();
});

// WEBBDEMO menu: own programs assembled in WASM, then started like a ROM file
// (per-game picture rate and sprite choice, recordings, savestates).
function buildProgramMenu() {
    const count = wasm._matnes_program_count();
    for (let index = 0; index < count; ++index) {
        const button = document.createElement("button");
        button.type = "button";
        button.textContent = wasm.UTF8ToString(wasm._matnes_program_name(index));
        button.setAttribute("aria-pressed", "false");
        button.addEventListener("click", () => {
            setMenu(false); // Show the program (the drawer covers a phone screen).
            startProgram(index);
        });
        programList.appendChild(button);
        programButtons.push(button);
    }
}

function markProgram(index) {
    currentProgram = index;
    programButtons.forEach((button, i) => button.setAttribute("aria-pressed", i === index ? "true" : "false"));
    programAbout.textContent = index >= 0 ? wasm.UTF8ToString(wasm._matnes_program_about(index)) : "";
}

function startProgram(index) {
    if (busy) return;
    const name = wasm.UTF8ToString(wasm._matnes_program_name(index));
    const address = wasm._matnes_build_program(index);
    if (!address) {
        showLoadError(name, "It could not be built: " + wasm.UTF8ToString(wasm._matnes_error()));
        return;
    }
    const bytes = wasm.HEAPU8.slice(address, address + wasm._matnes_program_size());
    flushBattery();
    wasm._matnes_unload();
    markProgram(index);
    startRomBytes(name, bytes, true);
    wasm._matnes_set_debugging(debugToggle.checked ? 1 : 0);
}

// A NUL-terminated UTF-8 copy on the WASM heap (free it with _free).
function heapString(text) {
    const bytes = new TextEncoder().encode(text);
    const address = wasm._malloc(bytes.length + 1);
    wasm.HEAPU8.set(bytes, address);
    wasm.HEAPU8[address + bytes.length] = 0;
    return address;
}

// .nes or .zip bytes -> {label, bytes} of the .nes, or null when the player
// cancels the choice between several games in one zip. Unpacking is C++
// (rom_file.h), the same code as matnes and matnes-check.
async function unpackRom(name, bytes) {
    const address = wasm._malloc(bytes.length);
    try {
        wasm.HEAPU8.set(bytes, address);
        const list = wasm._matnes_zip_entries(address, bytes.length);
        if (!list) throw new Error(wasm.UTF8ToString(wasm._matnes_error()));
        const entries = wasm.UTF8ToString(list).split("\n").filter(Boolean);
        let entry = "";
        if (entries.length > 1) {
            entry = await chooseZipEntry(name, entries);
            if (entry === null) return null;
        }
        const namePointer = heapString(name), entryPointer = heapString(entry);
        try {
            const result = wasm._matnes_unpack_rom(address, bytes.length, namePointer, entryPointer);
            if (!result) throw new Error(wasm.UTF8ToString(wasm._matnes_error()));
            const unpacked = wasm.HEAPU8.slice(result, result + wasm._matnes_unpacked_size());
            // Shown and stored under the zip's name (plus the game when it had several).
            const label = entry ? name + ": " + entry.replace(/^.*\//, "") : name;
            return {label, bytes: unpacked};
        } finally {
            wasm._free(namePointer);
            wasm._free(entryPointer);
        }
    } finally {
        wasm._free(address);
    }
}

// Several .nes files in one zip: a small chooser over the screen.
function chooseZipEntry(name, entries) {
    return new Promise((resolve) => {
        const box = byId("zip-choice"), list = byId("zip-choice-list");
        byId("zip-choice-name").textContent = name;
        list.textContent = "";
        const finish = (value) => {
            box.hidden = true;
            zipChoiceCancel = null;
            resolve(value);
        };
        for (const entry of entries) {
            const button = document.createElement("button");
            button.type = "button";
            button.textContent = entry.replace(/^.*\//, "").replace(/\.nes$/i, "");
            button.title = entry;
            button.addEventListener("click", () => finish(entry));
            list.appendChild(button);
        }
        zipChoiceCancel = () => finish(null);
        box.hidden = false;
        list.querySelector("button").focus();
    });
}
let zipChoiceCancel = null;
byId("zip-choice-cancel").addEventListener("click", () => zipChoiceCancel && zipChoiceCancel());

async function loadRom(name, readBytes) {
    if (busy) return;
    busy = true;
    updateControls();
    status.textContent = "Reading " + name + "…";
    try {
        const file = new Uint8Array(await readBytes());
        if (file.length > maxFileSize) throw new Error("The file is larger than 64 MiB.");
        const rom = await unpackRom(name, file);
        if (!rom) {
            status.textContent = "No game chosen.";
            return; // The running game goes on.
        }
        const bytes = rom.bytes;
        if (bytes.length < 16 || bytes.length > maxRomSize) throw new Error("Invalid ROM size (at most 8 MiB).");
        // An unknown mapper 69 dump: the board and region the player chose for
        // it before (kept with the stored ROM), or ask now.
        let profile = null;
        if (withHeapBytes(bytes, (address, length) => wasm._matnes_needs_board_choice(address, length))) {
            const crc = withHeapBytes(bytes, (address, length) => wasm._matnes_rom_crc(address, length));
            profile = (await storedProfile(crc)) || (await chooseBoard(rom.label));
            if (!profile) {
                status.textContent = "No board chosen.";
                return; // The running game goes on.
            }
        }
        await storedSave(withHeapBytes(bytes, (address, length) => wasm._matnes_rom_crc(address, length)));
        flushBattery();
        running = false;
        wasm._matnes_unload(); // Old machine, pictures and input go away.
        markProgram(-1);
        startRomBytes(rom.label, bytes, true, profile);
        wasm._matnes_set_debugging(debugToggle.checked ? 1 : 0);
        // Every valid iNES file is kept, also one whose mapper is not done yet.
        if (currentRom && currentRom.crc >= 0) rememberRom(currentRom);
    } catch (error) {
        flushBattery();
        running = false;
        wasm._matnes_unload(); // Never leave the old game looking as if the new one ran.
        showLoadError(name, error.message);
    } finally {
        busy = false;
        updateControls();
    }
}

// Loads ROM bytes with the per-game choice (or the select for a new game).
function startRomBytes(name, bytes, preferSaved, profile = null) {
    const address = wasm._malloc(bytes.length);
    if (!address) throw new Error("Not enough memory.");
    try {
        wasm.HEAPU8.set(bytes, address);
        const crc = wasm._matnes_rom_crc(address, bytes.length);
        const saved = crc >= 0 && preferSaved ? savedChoice(crc) : null;
        if (saved) regionSelect.value = saved;
        if (crc >= 0) saveChoice(crc, regionSelect.value);
        currentRom = {name, bytes, crc, profile};
        applySpriteLimit(crc);
        if (profile) wasm._matnes_load_explicit(address, bytes.length, profile.board, profile.region);
        else wasm._matnes_load(address, bytes.length, regionChoice());
        if (crc >= 0) restoreBattery(crc);
        byId("board-again").hidden = !profile;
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
    flushBattery();
    wasm._matnes_unload();
    startRomBytes(currentRom.name, currentRom.bytes, false, currentRom.profile);
    wasm._matnes_set_debugging(debugToggle.checked ? 1 : 0);
});

// ---- Unknown mapper 69 dumps: FME-7 or Sunsoft 5B, NTSC or PAL ------------
// The choice (board 1 FME-7 / 2 5B, region 0 NTSC / 1 PAL) is kept with the
// stored ROM in IndexedDB.
function withHeapBytes(bytes, use) {
    const address = wasm._malloc(bytes.length);
    try {
        wasm.HEAPU8.set(bytes, address);
        return use(address, bytes.length);
    } finally {
        wasm._free(address);
    }
}
// ---- Battery saves: IndexedDB "saves" keyed by the PRG+CHR CRC --------------
const saveCache = new Map(); // crc -> Uint8Array, read before a game starts.
let lastBatteryFlush = 0;
async function storedSave(crc) {
    if (saveCache.has(crc)) return saveCache.get(crc);
    try {
        const record = await romStore("readonly", (store) => store.get(crc), "saves");
        if (record && record.bytes) saveCache.set(crc, record.bytes);
        return record ? record.bytes : null;
    } catch (error) {
        return null;
    }
}
// Copies the RAM out now (before any unload) and stores it in the background.
function flushBattery() {
    if (!wasm || !currentRom || currentRom.crc < 0 || !wasm._matnes_has_battery() || !wasm._matnes_battery_dirty()) return;
    const pointer = wasm._matnes_battery_ram();
    const bytes = wasm.HEAPU8.slice(pointer, pointer + wasm._matnes_battery_size());
    wasm._matnes_battery_saved();
    const crc = currentRom.crc;
    saveCache.set(crc, bytes);
    romStore("readwrite", (store) => store.put({crc, bytes, saved: Date.now()}), "saves").catch((error) => {
        status.textContent = "Could not keep the battery save: " + (error && error.message);
    });
}
// Right after a load: the stored save, if the board has a battery.
function restoreBattery(crc) {
    if (!wasm._matnes_has_battery()) return;
    const bytes = saveCache.get(crc);
    if (bytes && !withHeapBytes(bytes, (address, length) => wasm._matnes_load_battery(address, length))) {
        status.textContent = "The stored battery save does not fit this board; not loaded.";
    }
}

async function storedProfile(crc) {
    try {
        const record = await romStore("readonly", (store) => store.get(crc));
        return record && record.profile ? record.profile : null;
    } catch (error) {
        return null;
    }
}
let boardChoiceCancel = null;
function chooseBoard(name) {
    return new Promise((resolve) => {
        const box = byId("board-choice");
        byId("board-choice-name").textContent = name;
        const finish = (value) => {
            box.hidden = true;
            boardChoiceCancel = null;
            resolve(value);
        };
        byId("board-choice-start").onclick = () => finish({
            board: byId("board-5b").checked ? 2 : 1,
            region: byId("region-pal").checked ? 1 : 0,
        });
        boardChoiceCancel = () => finish(null);
        box.hidden = false;
        box.scrollTop = 0;
        byId("board-choice-start").focus({preventScroll: true});
    });
}
byId("board-choice-cancel").addEventListener("click", () => boardChoiceCancel && boardChoiceCancel());
byId("board-again").addEventListener("click", async () => {
    if (!currentRom || !currentRom.profile || busy) return;
    setMenu(false);
    const profile = await chooseBoard(currentRom.name);
    if (!profile) return;
    flushBattery();
    wasm._matnes_unload();
    startRomBytes(currentRom.name, currentRom.bytes, false, profile);
    wasm._matnes_set_debugging(debugToggle.checked ? 1 : 0);
    if (currentRom.crc >= 0) rememberRom(currentRom);
});


function openFile(file) {
    loadRom(file.name, () => {
        if (file.size > maxFileSize) throw new Error("The file is larger than 64 MiB.");
        return file.arrayBuffer();
    });
}
fileInput.addEventListener("change", () => {
    const file = fileInput.files[0];
    if (!file) return;
    fileInput.value = "";
    openFile(file);
});
dropZone.addEventListener("click", () => fileInput.click());
// A .nes file can be dropped anywhere on the page; the drop zone lights up.
let dragDepth = 0;
const hasFiles = (event) => event.dataTransfer && Array.from(event.dataTransfer.types).includes("Files");
window.addEventListener("dragenter", (event) => {
    if (!hasFiles(event)) return;
    ++dragDepth;
    dropZone.classList.add("over");
});
window.addEventListener("dragleave", () => {
    if (--dragDepth <= 0) {
        dragDepth = 0;
        dropZone.classList.remove("over");
    }
});
window.addEventListener("dragover", (event) => {
    if (!hasFiles(event)) return;
    event.preventDefault();
    event.dataTransfer.dropEffect = wasm && !busy ? "copy" : "none";
});
window.addEventListener("drop", (event) => {
    if (!hasFiles(event)) return;
    event.preventDefault(); // Never let the browser navigate to the file.
    dragDepth = 0;
    dropZone.classList.remove("over");
    const file = event.dataTransfer.files[0];
    if (file && wasm && !busy) openFile(file);
});

// ---- Your ROMs: kept in IndexedDB (ROMs are 40 KiB-1 MiB; localStorage only
// holds a few MiB of strings). Keyed by PRG+CHR CRC, so a file is kept once.
// Nothing is ever uploaded.
function romDatabase() {
    return new Promise((resolve, reject) => {
        if (!window.indexedDB) return reject(new Error("IndexedDB is not available"));
        const request = indexedDB.open("matnes", 2);
        request.onupgradeneeded = () => {
            const db = request.result;
            if (!db.objectStoreNames.contains("roms")) db.createObjectStore("roms", {keyPath: "crc"});
            // Battery saves, keyed by the PRG+CHR CRC like the ROMs; kept when a ROM is removed.
            if (!db.objectStoreNames.contains("saves")) db.createObjectStore("saves", {keyPath: "crc"});
        };
        request.onsuccess = () => resolve(request.result);
        request.onerror = () => reject(request.error);
    });
}
async function romStore(mode, use, storeName = "roms") {
    const db = await romDatabase();
    try {
        return await new Promise((resolve, reject) => {
            const transaction = db.transaction(storeName, mode);
            const request = use(transaction.objectStore(storeName));
            transaction.oncomplete = () => resolve(request ? request.result : undefined);
            transaction.onerror = () => reject(transaction.error);
            transaction.onabort = () => reject(transaction.error);
        });
    } finally {
        db.close();
    }
}
async function rememberRom(rom) {
    try {
        await romStore("readwrite", (store) => store.put({crc: rom.crc, name: rom.name, bytes: rom.bytes,
                                                          profile: rom.profile || null, lastPlayed: Date.now()}));
    } catch (error) {
        status.textContent = "Could not keep " + rom.name + " in this browser: " + (error && error.message);
    }
    renderRomList();
}
const sizeText = (bytes) => (bytes >= 1024 * 1024 ? (bytes / 1048576).toFixed(1) + " MiB" : Math.round(bytes / 1024) + " KiB");
async function renderRomList() {
    let roms = [];
    try {
        roms = await romStore("readonly", (store) => store.getAll());
    } catch (error) {
        byId("my-roms").hidden = true;
        return;
    }
    roms.sort((a, b) => b.lastPlayed - a.lastPlayed);
    const list = byId("rom-list");
    list.textContent = "";
    for (const rom of roms) {
        const item = document.createElement("li");
        const play = document.createElement("button");
        play.type = "button";
        play.className = "play";
        play.textContent = rom.name.replace(/\.(nes|zip)$/i, "");
        play.title = "Play " + rom.name;
        play.addEventListener("click", () => {
            loadRom(rom.name, async () => rom.bytes.buffer.slice(rom.bytes.byteOffset, rom.bytes.byteOffset + rom.bytes.byteLength));
        });
        const size = document.createElement("span");
        size.className = "size";
        size.textContent = sizeText(rom.bytes.byteLength);
        const remove = document.createElement("button");
        remove.type = "button";
        remove.className = "remove";
        remove.textContent = "Remove";
        remove.setAttribute("aria-label", "Remove " + rom.name + " from this browser");
        remove.addEventListener("click", async () => {
            try {
                await romStore("readwrite", (store) => store.delete(rom.crc));
            } catch (error) {
                status.textContent = "Could not remove " + rom.name + ".";
            }
            renderRomList();
        });
        item.append(play, size, remove);
        list.appendChild(item);
    }
    byId("my-roms").hidden = roms.length === 0;
    updateControls();
}

// ---- The drawer: everything that is not pause, reset or fullscreen --------
function setMenu(open) {
    drawer.hidden = !open;
    menuButton.setAttribute("aria-expanded", open ? "true" : "false");
    if (open) byId("menu-close").focus();
    else screenCanvas.focus();
}
menuButton.addEventListener("click", () => setMenu(drawer.hidden));
byId("menu-close").addEventListener("click", () => setMenu(false));

pauseButton.addEventListener("click", () => {
    pausedByHiding = false;
    byId("resume-overlay").hidden = true;
    setPaused(!paused);
});

resetButton.addEventListener("click", () => {
    wasm._matnes_reset();
    screenCanvas.focus();
});

const boundCodes = () => new Set(bindings.players.flatMap((p) => [...p.keys, ...p.alt]).filter(Boolean));
window.addEventListener("keydown", (event) => {
    if (capture && capture.kind !== "pad") {
        event.preventDefault();
        captureKey(event.code);
        return;
    }
    if (capture && event.code === "Escape") return finishCapture("Cancelled.");
    if (event.code === "Escape") {
        event.preventDefault();
        if (zipChoiceCancel) zipChoiceCancel();
        else if (boardChoiceCancel) boardChoiceCancel();
        else if (!byId("load-error").hidden) hideLoadError();
        else setMenu(drawer.hidden);
        return;
    }
    if (event.target instanceof HTMLInputElement || event.target instanceof HTMLSelectElement) return;
    if (event.code === "KeyF" || (event.code === "Enter" && event.altKey)) {
        event.preventDefault();
        toggleFullscreen();
        return;
    }
    if (!boundCodes().has(event.code)) return;
    event.preventDefault();
    pressed.add(event.code);
});
window.addEventListener("keyup", (event) => pressed.delete(event.code));
// No stuck buttons when the page loses focus or is hidden.
window.addEventListener("blur", () => setButtons(0));
// A hidden page (another tab, a minimised window, a phone switching apps)
// pauses the game and silences the sound; coming back resumes it with no
// catch-up (the session restarts its pacer on unpause). If the browser wants
// a tap before sound may play again, an overlay asks for one.
let pausedByHiding = false;
function pageHidden() {
    setButtons(0);
    flushBattery(); // A hidden tab may be closed without another chance.
    if (wasm && running && !paused) {
        pausedByHiding = true;
        setPaused(true);
    }
    if (audioContext && audioContext.state === "running") audioContext.suspend();
}
async function pageShown() {
    if (!pausedByHiding) return;
    if (audioContext && audioContext.state !== "running") {
        try {
            await audioContext.resume();
        } catch (error) {
            // Needs a gesture: the overlay below.
        }
    }
    if (audioContext && audioContext.state !== "running") {
        byId("resume-overlay").hidden = false; // "Paused - tap to continue".
        return;
    }
    resumeAfterHiding();
}
function resumeAfterHiding() {
    byId("resume-overlay").hidden = true;
    if (!pausedByHiding) return;
    pausedByHiding = false;
    if (wasm && running && paused) setPaused(false);
    screenCanvas.focus();
}
document.addEventListener("visibilitychange", () => (document.hidden ? pageHidden() : pageShown()));
window.addEventListener("pagehide", pageHidden);
document.addEventListener("freeze", pageHidden); // Page Lifecycle: a backgrounded mobile page.
window.addEventListener("pageshow", (event) => {
    if (event.persisted) pageShown(); // Back from the back/forward cache.
});
byId("resume-overlay").addEventListener("click", async () => {
    if (audioContext) {
        try {
            await audioContext.resume(); // Inside the tap, so the browser allows it.
        } catch (error) {
            // Play silently rather than stay stuck.
        }
    }
    resumeAfterHiding();
});

// ---- Fullscreen, scaling and the sprite limit -----------------------------
function toggleFullscreen() {
    if (document.fullscreenElement) {
        document.exitFullscreen();
    } else if (window.matnesTouch && window.matnesTouch.visible() && window.matnesPwa) {
        // Phones: the whole page (picture and touch controls), locked to landscape (pwa.js).
        window.matnesPwa.playFullscreen().catch(() => {
            status.textContent = "Fullscreen is not allowed here.";
        });
    } else if (screenCanvas.requestFullscreen) {
        screenCanvas.requestFullscreen().catch(() => {
            status.textContent = "Fullscreen is not allowed here.";
        });
    }
}
byId("fullscreen").addEventListener("click", toggleFullscreen);
document.addEventListener("fullscreenchange", () => fitScreen());
// Phones: fill the width (integer steps would leave a small picture there).
const defaultScale = () => (Math.min(window.innerWidth, window.innerHeight) < 600 ? "fill" : "integer");
function loadScale() {
    try {
        return localStorage.getItem("matnes-scale") || defaultScale();
    } catch (error) {
        return defaultScale();
    }
}
byId("scale").value = loadScale();
byId("scale").addEventListener("change", () => {
    if (wasm) wasm._matnes_set_integer_scale(byId("scale").value === "integer" ? 1 : 0);
    fitScreen();
    try {
        localStorage.setItem("matnes-scale", byId("scale").value);
    } catch (error) {
        // Not remembered.
    }
});
// Sprite limit per game (localStorage, keyed by PRG+CHR CRC); default off.
function applySpriteLimit(crc) {
    let hardware = false;
    try {
        hardware = localStorage.getItem("matnes-sprites-" + crc) === "on";
    } catch (error) {
        // Default.
    }
    byId("sprite-limit").checked = hardware;
    if (wasm) wasm._matnes_set_sprite_limit(hardware ? 1 : 0);
}
byId("sprite-limit").addEventListener("change", () => {
    const hardware = byId("sprite-limit").checked;
    if (wasm) wasm._matnes_set_sprite_limit(hardware ? 1 : 0);
    try {
        localStorage.setItem("matnes-sprites-" + (currentRom ? currentRom.crc : "demo"), hardware ? "on" : "off");
    } catch (error) {
        // Not remembered.
    }
});
function loadBlend() {
    try {
        return localStorage.getItem("matnes-blend") || "0";
    } catch (error) {
        return "0";
    }
}
function loadPixels() {
    try {
        return localStorage.getItem("matnes-pixels") || "0";
    } catch (error) {
        return "0";
    }
}
byId("pixels").value = loadPixels();
byId("pixels").addEventListener("change", () => {
    if (wasm) wasm._matnes_set_pixels(Number(byId("pixels").value));
    try {
        localStorage.setItem("matnes-pixels", byId("pixels").value);
    } catch (error) {
        // Private mode: the choice lasts for this page only.
    }
});
byId("blend").value = loadBlend();
byId("blend").addEventListener("change", () => {
    if (wasm) wasm._matnes_set_blend(Number(byId("blend").value));
    try {
        localStorage.setItem("matnes-blend", byId("blend").value);
    } catch (error) {
        // Not remembered.
    }
});
function loadRunAhead() {
    try {
        return localStorage.getItem("matnes-run-ahead") || "0";
    } catch (error) {
        return "0";
    }
}
byId("run-ahead").value = loadRunAhead();
byId("run-ahead").addEventListener("change", () => {
    if (wasm) wasm._matnes_set_run_ahead(Number(byId("run-ahead").value));
    try {
        localStorage.setItem("matnes-run-ahead", byId("run-ahead").value);
    } catch (error) {
        // Not remembered.
    }
});
byId("binding-player").addEventListener("change", renderBindings);
byId("bindings-reset").addEventListener("click", () => {
    const player = Number(byId("binding-player").value);
    bindings.players[player] = defaultBindings().players[player];
    finishCapture("Defaults restored for player " + (player + 1) + ".");
});

// Integer scaling on the page: the framed canvas is exactly the largest whole
// multiple of 256x240 device pixels that fits the stage, so there is no black
// margin inside the frame. Fill and fullscreen use the CSS size.
const screenBorder = 4;
function fitScreen() {
    const wrap = byId("screen-wrap");
    if (document.fullscreenElement || byId("scale").value !== "integer") {
        screenCanvas.style.width = screenCanvas.style.height = wrap.style.width = "";
        return;
    }
    const ratio = window.devicePixelRatio || 1;
    const room = document.querySelector(".stage").clientWidth - 2 * screenBorder;
    const factor = Math.max(1, Math.floor((room * ratio) / 256));
    const width = (256 * factor) / ratio + 2 * screenBorder, height = (240 * factor) / ratio + 2 * screenBorder;
    screenCanvas.style.width = width + "px";
    screenCanvas.style.height = height + "px";
    wrap.style.width = width + "px";
}

function resizeScreen() {
    // The drawing buffer covers the content box (inside the border), so whole
    // scale steps stay whole on screen.
    const bounds = screenCanvas.getBoundingClientRect();
    const borders = screenCanvas.offsetWidth - screenCanvas.clientWidth;
    const ratio = window.devicePixelRatio || 1;
    const error = wasm._matnes_draw_screen(Math.round((bounds.width - borders) * ratio),
                                           Math.round((bounds.height - borders) * ratio));
    if (error) screenStatus.textContent = "The picture could not be shown: " + wasm.UTF8ToString(error);
}

async function init() {
    try {
        wasm = await createMatnes();
    } catch (error) {
        status.textContent = "WebAssembly could not start: " + error.message;
        return;
    }
    byId("version").textContent = wasm.UTF8ToString(wasm._matnes_version());
    const buildType = document.createElement("span");
    buildType.className = "build-type";
    buildType.textContent = " (" + wasm.UTF8ToString(wasm._matnes_build_type()) + ")";
    byId("version").appendChild(buildType);
    wasm._matnes_set_integer_scale(byId("scale").value === "integer" ? 1 : 0);
    wasm._matnes_set_run_ahead(Number(byId("run-ahead").value));
    wasm._matnes_set_blend(Number(byId("blend").value));
    wasm._matnes_set_pixels(Number(byId("pixels").value));
    renderBindings();
    new ResizeObserver(resizeScreen).observe(screenCanvas);
    new ResizeObserver(fitScreen).observe(document.querySelector(".stage"));
    window.addEventListener("resize", () => {
        fitScreen();
        resizeScreen();
    });
    fitScreen();
    resizeScreen();
    byId("gl-info").textContent = "Graphics: " + wasm.UTF8ToString(wasm._matnes_gl_description());
    buildProgramMenu();
    renderRomList();
    startProgram(0); // WEBBDEMO: Rostbit starts at once.
    requestAnimationFrame(frame);
}

init();
