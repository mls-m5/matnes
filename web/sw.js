// SPDX-License-Identifier: CC0-1.0
// Service worker for the installable web app. The build writes the matnes
// version into VERSION (cmake/web_service_worker.cmake), so every build is a
// new worker with its own cache; the page asks before switching to it.
"use strict";

const VERSION = "@MATNES_VERSION@";
const CACHE = "matnes-" + VERSION;
const FILES = ["./", "index.html", "app.js", "touch.js", "pwa.js", "matnes.js", "matnes.wasm", "matnes-pixel.ttf",
               "manifest.json", "icons/icon-192.png", "icons/icon-512.png", "icons/icon-maskable-512.png"];

self.addEventListener("install", (event) => {
    // Fresh copies from the server, not the HTTP cache.
    event.waitUntil(caches.open(CACHE).then((cache) => cache.addAll(FILES.map((f) => new Request(f, {cache: "reload"})))));
});

self.addEventListener("activate", (event) => {
    event.waitUntil((async () => {
        for (const name of await caches.keys()) {
            if (name.startsWith("matnes-") && name !== CACHE) await caches.delete(name);
        }
        await self.clients.claim();
    })());
});

self.addEventListener("message", (event) => {
    if (event.data === "skip-waiting") self.skipWaiting();
});

// The site's own files come from this version's cache (offline, and no mix of
// versions); anything else goes to the network.
self.addEventListener("fetch", (event) => {
    const request = event.request;
    if (request.method !== "GET" || new URL(request.url).origin !== self.location.origin) return;
    event.respondWith((async () => {
        const cache = await caches.open(CACHE);
        const hit = await cache.match(request, {ignoreSearch: true}) ||
                    (request.mode === "navigate" ? await cache.match("index.html") : undefined);
        return hit || fetch(request);
    })());
});
