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
const maxRomSize = 8 * 1024 * 1024;

// ---- Input: keyboard and gamepads, two players, rebindable --------------
// NES button order = mask bits: A, B, Select, Start, Up, Down, Left, Right.
const buttonLabels = ["A", "B", "Select", "Start", "Upp", "Ner", "Vänster", "Höger"];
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
            finishCapture("Knappen sparad.");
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
    return input.type === "button" ? "Knapp " + input.index : "Spak " + input.index + (input.dir > 0 ? "+" : "−");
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
            cell.textContent = active ? (kind === "pad" ? "Tryck en knapp…" : "Tryck en tangent…")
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
    if (code === "Escape") return finishCapture("Avbrutet.");
    if (reservedCodes.has(code)) {
        byId("binding-help").textContent = code + " är reserverad (helskärm/meny). Välj en annan tangent.";
        return;
    }
    // A key belongs to one NES button: clear it everywhere first.
    for (const p of bindings.players) {
        p.keys = p.keys.map((c) => (c === code ? null : c));
        p.alt = p.alt.map((c) => (c === code ? null : c));
    }
    bindings.players[capture.player][capture.kind === "key" ? "keys" : "alt"][capture.button] = code;
    finishCapture("Tangenten sparad.");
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
const modeLabels = {1: "60 Hz NTSC", 2: "PAL låst", 3: "exakt PAL", 4: "profil"};

const stateControls = ["save-slot", "load-slot", "download-slot", "upload-slot", "rewind", "record", "play-recording"];

function updateControls() {
    fileInput.disabled = regionSelect.disabled = !wasm || busy;
    for (const button of programButtons) button.disabled = !wasm || busy;
    for (const id of stateControls) byId(id).disabled = !running;
    byId("record").textContent = wasm && wasm._matnes_recording() ? "Stoppa inspelning och ladda ned" : "Spela in";
    pauseButton.disabled = resetButton.disabled = !running;
    pauseButton.textContent = paused ? "Fortsätt" : "Pausa";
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
        // H: say so when the emulation cannot keep up.
        slowSeconds = !paused && speedFactor < 0.98 ? slowSeconds + 1 : 0;
        const warning = byId("warning");
        warning.hidden = slowSeconds < 2;
        if (!warning.hidden) {
            warning.textContent = `Emuleringen hinner inte med (Debug-bygge?) ${emulateMs.toFixed(1)} ms per bild, ` +
                `fart ${speedFactor.toFixed(2)}`;
        }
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

// WEBBDEMO menu: own programs assembled in WASM, then started like a ROM file
// (per-game picture rate and sprite choice, recordings, savestates).
function buildProgramMenu() {
    const count = wasm._matnes_program_count();
    for (let index = 0; index < count; ++index) {
        const button = document.createElement("button");
        button.type = "button";
        button.textContent = wasm.UTF8ToString(wasm._matnes_program_name(index));
        button.setAttribute("aria-pressed", "false");
        button.addEventListener("click", () => startProgram(index));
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
        status.textContent = "Could not build " + name + ": " + wasm.UTF8ToString(wasm._matnes_error());
        return;
    }
    const bytes = wasm.HEAPU8.slice(address, address + wasm._matnes_program_size());
    wasm._matnes_unload();
    markProgram(index);
    startRomBytes(name, bytes, true);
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
        markProgram(-1);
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
        applySpriteLimit(crc);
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

const boundCodes = () => new Set(bindings.players.flatMap((p) => [...p.keys, ...p.alt]).filter(Boolean));
window.addEventListener("keydown", (event) => {
    if (capture && capture.kind !== "pad") {
        event.preventDefault();
        captureKey(event.code);
        return;
    }
    if (capture && event.code === "Escape") return finishCapture("Avbrutet.");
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
document.addEventListener("visibilitychange", () => {
    if (document.hidden) setButtons(0);
});

// ---- Fullscreen, scaling and the sprite limit -----------------------------
function toggleFullscreen() {
    if (document.fullscreenElement) {
        document.exitFullscreen();
    } else if (screenCanvas.requestFullscreen) {
        screenCanvas.requestFullscreen().catch(() => {
            status.textContent = "Helskärm tillåts inte här.";
        });
    }
}
byId("fullscreen").addEventListener("click", toggleFullscreen);
document.addEventListener("fullscreenchange", () => resizeScreen());
function loadScale() {
    try {
        return localStorage.getItem("matnes-scale") || "integer";
    } catch (error) {
        return "integer";
    }
}
byId("scale").value = loadScale();
byId("scale").addEventListener("change", () => {
    if (wasm) wasm._matnes_set_integer_scale(byId("scale").value === "integer" ? 1 : 0);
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
    finishCapture("Standard återställd för spelare " + (player + 1) + ".");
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
    byId("version").textContent = wasm.UTF8ToString(wasm._matnes_version()) + " (" +
        wasm.UTF8ToString(wasm._matnes_build_type()) + ")";
    wasm._matnes_set_integer_scale(byId("scale").value === "integer" ? 1 : 0);
    wasm._matnes_set_run_ahead(Number(byId("run-ahead").value));
    renderBindings();
    new ResizeObserver(resizeScreen).observe(screenCanvas);
    window.addEventListener("resize", resizeScreen);
    resizeScreen();
    buildProgramMenu();
    startProgram(0); // WEBBDEMO: Rostbit starts at once.
    requestAnimationFrame(frame);
}

init();
