// SPDX-License-Identifier: CC0-1.0
// On-screen touch controls for phones and tablets: a D-pad (eight directions,
// slide between them), B and A (slide between them), Select and Start.
// Multi-touch through pointer events. Shown on touch devices, or as chosen in
// the menu (Buttons > Touch controls); size, opacity and vibration are saved.
// app.js ORs matnesTouch.mask() into player 1's buttons, the same path as the
// keyboard and the Gamepad API.
"use strict";

(function () {
    const A = 0x01, B = 0x02, SELECT = 0x04, START = 0x08, UP = 0x10, DOWN = 0x20, LEFT = 0x40, RIGHT = 0x80;
    // Eight 45-degree sectors from the right, counter-clockwise (screen y down).
    const SECTORS = [RIGHT, RIGHT | UP, UP, UP | LEFT, LEFT, LEFT | DOWN, DOWN, DOWN | RIGHT];
    const STORE = "matnes-touch";
    const defaults = {show: "auto", size: 100, opacity: 55, vibrate: true};

    function load() {
        try {
            return Object.assign({}, defaults, JSON.parse(localStorage.getItem(STORE)) || {});
        } catch (error) {
            return Object.assign({}, defaults);
        }
    }
    const settings = load();
    function save() {
        try {
            localStorage.setItem(STORE, JSON.stringify(settings));
        } catch (error) {
            // Private mode: not remembered.
        }
    }

    const coarse = window.matchMedia ? window.matchMedia("(pointer: coarse)") : null;
    const touchDevice = () => (coarse ? coarse.matches : false) || (navigator.maxTouchPoints || 0) > 0 && !(
        window.matchMedia && window.matchMedia("(pointer: fine)").matches);
    const visible = () => settings.show === "on" || (settings.show === "auto" && touchDevice());

    const root = document.createElement("div");
    root.id = "touch-controls";
    root.setAttribute("aria-hidden", "true"); // The keyboard and screen readers use the real controls.
    root.innerHTML =
        '<div class="touch-side touch-left"><div class="touch-dpad" data-pad>' +
        '<span class="arm up"></span><span class="arm down"></span><span class="arm left"></span>' +
        '<span class="arm right"></span><span class="hub"></span></div></div>' +
        '<div class="touch-middle"><div class="touch-small" data-mask="4">SELECT</div>' +
        '<div class="touch-small" data-mask="8">START</div></div>' +
        '<div class="touch-side touch-right"><div class="touch-ab">' +
        '<div class="touch-round" data-mask="2">B</div><div class="touch-round" data-mask="1">A</div></div></div>';
    const pad = root.querySelector("[data-pad]");
    const arms = {[UP]: ".up", [DOWN]: ".down", [LEFT]: ".left", [RIGHT]: ".right"};

    const pointers = new Map(); // pointerId -> {pad: boolean, mask}
    let mask = 0;

    function padMask(x, y) {
        const box = pad.getBoundingClientRect();
        const dx = x - (box.left + box.width / 2), dy = y - (box.top + box.height / 2);
        const radius = box.width / 2;
        if (Math.hypot(dx, dy) < radius * 0.2) return 0; // Dead centre.
        const angle = Math.atan2(-dy, dx);
        return SECTORS[(Math.round(angle / (Math.PI / 4)) + 8) % 8];
    }
    function buttonMask(x, y) {
        const target = document.elementFromPoint(x, y);
        const button = target && target.closest && target.closest("#touch-controls [data-mask]");
        return button ? Number(button.dataset.mask) : 0;
    }
    function track(event) {
        const state = pointers.get(event.pointerId);
        if (!state) return;
        state.mask = state.pad ? padMask(event.clientX, event.clientY) : buttonMask(event.clientX, event.clientY);
        update();
    }
    function update() {
        let next = 0;
        for (const state of pointers.values()) next |= state.mask;
        const fresh = next & ~mask;
        mask = next;
        if (fresh && settings.vibrate && navigator.vibrate) navigator.vibrate(12);
        for (const [bit, selector] of Object.entries(arms)) {
            pad.querySelector(selector).classList.toggle("on", (mask & Number(bit)) !== 0);
        }
        for (const button of root.querySelectorAll("[data-mask]")) {
            button.classList.toggle("on", (mask & Number(button.dataset.mask)) !== 0);
        }
    }
    function release() {
        pointers.clear();
        update();
    }

    root.addEventListener("pointerdown", (event) => {
        event.preventDefault();
        // Pointer capture keeps the moves coming when a finger slides off.
        try {
            root.setPointerCapture(event.pointerId);
        } catch (error) {
            // Synthetic events in tests have no active pointer.
        }
        const onPad = !!(event.target.closest && event.target.closest("[data-pad]"));
        pointers.set(event.pointerId, {pad: onPad, mask: 0});
        track(event);
    });
    root.addEventListener("pointermove", track);
    for (const type of ["pointerup", "pointercancel", "lostpointercapture"]) {
        root.addEventListener(type, (event) => {
            if (pointers.delete(event.pointerId)) update();
        });
    }
    root.addEventListener("contextmenu", (event) => event.preventDefault());
    window.addEventListener("blur", release);
    document.addEventListener("visibilitychange", () => { if (document.hidden) release(); });

    function apply() {
        const on = visible();
        root.hidden = !on;
        document.documentElement.classList.toggle("touch-on", on);
        document.documentElement.style.setProperty("--touch-scale", String(settings.size / 100));
        document.documentElement.style.setProperty("--touch-opacity", String(settings.opacity / 100));
        if (!on) release();
        window.dispatchEvent(new Event("resize")); // The picture is fitted again.
    }

    // Settings in the menu (Buttons > Touch controls).
    function settingsPanel(holder) {
        holder.innerHTML =
            '<p><label for="touch-show">Touch controls:</label> <select id="touch-show">' +
            '<option value="auto">On touch screens</option><option value="on">Always</option>' +
            '<option value="off">Off</option></select></p>' +
            '<p><label for="touch-size">Size</label> <input id="touch-size" type="range" min="60" max="160" step="5"> ' +
            '<span id="touch-size-value"></span></p>' +
            '<p><label for="touch-opacity">Opacity</label> <input id="touch-opacity" type="range" min="15" max="100" step="5"> ' +
            '<span id="touch-opacity-value"></span></p>' +
            '<p><label><input id="touch-vibrate" type="checkbox"> Vibrate on press (where the phone allows it)</label></p>';
        const show = holder.querySelector("#touch-show"), size = holder.querySelector("#touch-size");
        const opacity = holder.querySelector("#touch-opacity"), vibrate = holder.querySelector("#touch-vibrate");
        const labels = () => {
            holder.querySelector("#touch-size-value").textContent = settings.size + " %";
            holder.querySelector("#touch-opacity-value").textContent = settings.opacity + " %";
        };
        show.value = settings.show;
        size.value = settings.size;
        opacity.value = settings.opacity;
        vibrate.checked = settings.vibrate;
        labels();
        show.addEventListener("change", () => { settings.show = show.value; save(); apply(); });
        size.addEventListener("input", () => { settings.size = Number(size.value); save(); labels(); apply(); });
        opacity.addEventListener("input", () => { settings.opacity = Number(opacity.value); save(); labels(); apply(); });
        vibrate.addEventListener("change", () => { settings.vibrate = vibrate.checked; save(); });
    }

    document.addEventListener("DOMContentLoaded", () => {
        const stage = document.querySelector(".stage");
        const wrap = document.getElementById("screen-wrap");
        stage.insertBefore(root, wrap.nextSibling);
        const holder = document.getElementById("touch-settings");
        if (holder) settingsPanel(holder);
        if (coarse && coarse.addEventListener) coarse.addEventListener("change", apply);
        apply();
    });

    window.matnesTouch = {
        mask: () => mask,
        visible: () => !root.hidden,
        release,
    };
})();
