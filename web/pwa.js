// SPDX-License-Identifier: CC0-1.0
// Installable web app: registers the service worker (sw.js, generated per
// build version, caches the site for offline use), offers a new version with a
// "Reload" prompt instead of switching under a running game, and plays in
// fullscreen with the screen locked to landscape on phones.
"use strict";

(function () {
    // Fullscreen for the whole page (picture and touch controls), then landscape
    // where the browser allows a lock (Android Chrome in fullscreen; iOS has none).
    async function playFullscreen() {
        const page = document.documentElement;
        if (!page.requestFullscreen) throw new Error("no fullscreen");
        await page.requestFullscreen({navigationUI: "hide"});
        try {
            if (screen.orientation && screen.orientation.lock) await screen.orientation.lock("landscape");
        } catch (error) {
            // Not allowed here (desktop, iOS): the page fits either orientation.
        }
    }
    document.addEventListener("fullscreenchange", () => {
        if (!document.fullscreenElement && screen.orientation && screen.orientation.unlock) {
            try {
                screen.orientation.unlock();
            } catch (error) {
                // Nothing was locked.
            }
        }
    });

    function offerUpdate(worker) {
        const banner = document.getElementById("update-banner");
        if (!banner) return;
        banner.hidden = false;
        document.getElementById("update-reload").onclick = () => {
            accepted = true;
            worker.postMessage("skip-waiting");
        };
        document.getElementById("update-later").onclick = () => { banner.hidden = true; };
    }

    let accepted = false;
    async function register() {
        if (!("serviceWorker" in navigator) || !window.isSecureContext) return;
        try {
            const registration = await navigator.serviceWorker.register("sw.js");
            // The first install takes over silently; later versions wait for the player.
            if (registration.waiting && navigator.serviceWorker.controller) offerUpdate(registration.waiting);
            registration.addEventListener("updatefound", () => {
                const worker = registration.installing;
                if (!worker) return;
                worker.addEventListener("statechange", () => {
                    if (worker.state === "installed" && navigator.serviceWorker.controller) offerUpdate(worker);
                });
            });
            navigator.serviceWorker.addEventListener("controllerchange", () => {
                if (accepted) location.reload();
            });
        } catch (error) {
            // No offline copy; the page works as before.
        }
    }
    window.addEventListener("load", register);

    window.matnesPwa = {playFullscreen};
})();
