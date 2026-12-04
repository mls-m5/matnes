"use strict";

const byId = (id) => document.getElementById(id);
const screenCanvas = byId("screen");
const example = byId("example");
const fileInput = byId("rom");
const step = byId("step");
const run = byId("run");
const status = byId("status");
const regionSelect = byId("region");
const maxRomSize = 8 * 1024 * 1024;

let wasm;
let loaded = false;
let busy = false;
let frame = null;

function updateControls() {
    example.disabled = fileInput.disabled = regionSelect.disabled = !wasm || busy;
    step.disabled = !loaded || frame !== null;
    run.disabled = !loaded;
    run.textContent = frame === null ? "Starta" : "Pausa";
}

function stop() {
    if (frame !== null) cancelAnimationFrame(frame);
    frame = null;
    updateControls();
}

function showRegisters() {
    const hex = (value, digits) => "$" + value.toString(16).toUpperCase().padStart(digits, "0");
    byId("pc").textContent = loaded ? hex(wasm._matnes_pc(), 4) : "–";
    byId("accumulator").textContent = loaded ? hex(wasm._matnes_accumulator(), 2) : "–";
    byId("ram").textContent = loaded ? hex(wasm._matnes_read_ram(0x10), 2) : "–";
}

function tick(cycles) {
    if (wasm._matnes_tick(cycles) < 0) {
        showRegisters();
        loaded = false;
        stop();
        status.textContent = "CPU:n stannade: " + wasm.UTF8ToString(wasm._matnes_error());
        return false;
    }
    showRegisters();
    return true;
}

async function loadRom(name, readBytes, isExample = false) {
    if (busy) return;
    busy = true;
    loaded = false;
    stop();
    showRegisters();
    status.textContent = "Läser " + name + "…";
    try {
        const bytes = new Uint8Array(await readBytes());
        if (bytes.length < 16 || bytes.length > maxRomSize) {
            throw new Error("Ogiltig ROM-storlek (max 8 MiB).");
        }
        const address = wasm._malloc(bytes.length);
        if (!address) throw new Error("Inte tillräckligt med minne.");
        try {
            wasm.HEAPU8.set(bytes, address);
            const region = {auto: 0, ntsc: 1, pal: 2}[regionSelect.value] ?? 0;
            loaded = wasm._matnes_load(address, bytes.length, region) === 1;
        } finally {
            wasm._free(address);
        }
        if (!loaded) throw new Error(wasm.UTF8ToString(wasm._matnes_error()));
        showRegisters();
        status.textContent = "Laddad: " + name + " (" + (wasm._matnes_region() === 1 ? "PAL" : "NTSC") + ")";
        if (isExample && tick(5)) {
            status.textContent = wasm._matnes_read_ram(0x10) === 0x42
                ? "Exemplet godkänt: RAM[$0010] = $42."
                : "Exemplet misslyckades: väntade $42 i RAM[$0010].";
        }
    } catch (error) {
        status.textContent = "Kunde inte öppna " + name + ": " + error.message;
    } finally {
        busy = false;
        updateControls();
    }
}

example.addEventListener("click", () => {
    loadRom("ram-smoke.nes", async () => {
        const response = await fetch("examples/ram-smoke.nes");
        if (!response.ok) throw new Error("Exempelfilen kunde inte hämtas.");
        return response.arrayBuffer();
    }, true);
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

step.addEventListener("click", () => {
    if (tick(5)) status.textContent = "Körde 5 CPU-cykler.";
});

run.addEventListener("click", () => {
    if (frame !== null) {
        stop();
        status.textContent = "Pausad.";
        return;
    }
    const advance = () => {
        if (tick(1000)) frame = requestAnimationFrame(advance);
    };
    frame = requestAnimationFrame(advance);
    updateControls();
    status.textContent = "Kör CPU (diagnostik, inte realtid)…";
});

function resizeScreen() {
    const bounds = screenCanvas.getBoundingClientRect();
    const ratio = window.devicePixelRatio || 1;
    const error = wasm._matnes_draw_screen(Math.round(bounds.width * ratio),
                                          Math.round(bounds.height * ratio));
    byId("screen-status").textContent = error
        ? "Bildtestet kunde inte visas: " + wasm.UTF8ToString(error)
        : "Testmönster – inte spelgrafik.";
}

async function init() {
    try {
        wasm = await createMatnes();
        status.textContent = "Välj en ROM eller kör exemplet.";
        updateControls();
    } catch (error) {
        status.textContent = "WebAssembly kunde inte starta: " + error.message;
        return;
    }
    new ResizeObserver(resizeScreen).observe(screenCanvas);
    window.addEventListener("resize", resizeScreen);
}

init();
