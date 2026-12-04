# Roadmap: picture and frame pacing on desktop and web

**Goal:** The same C++ renderer on desktop and web. The CPU builds the picture line by line, the GPU shows finished frames, and smooth frame pacing is the default. This is a draft; start with step 1 before we change the PPU.

## 1. Show the same test image on both platforms

- [x] Add a canvas to `web/index.html` and create the WebGL 2 context from C++. On desktop, SDL2 creates an OpenGL ES 3 window. Context and presentation live outside the shared renderer.
- [x] Show a static test pattern (256 × 240, RGBA) with four different corner markers. Create a texture once, use nearest-neighbor filtering and keep the image's aspect ratio when the window is resized. JavaScript only handles the browser glue.
- [x] **Verified:** colors and sharp pixel edges in SDL/OpenGL ES (offscreen) and Chromium/WebGL 2. The example ROM still writes `$42` to RAM in Chromium, even when WebGL 2 is missing.

On Debian/Ubuntu the desktop build uses `libsdl2-dev` and `libgles-dev`:

```sh
cmake -S . -B build/cmake
cmake --build build/cmake
./build/cmake/matnes
```

The earlier MatGui/PPU demo is available as the target `matnes_ppu_demo` with `-DMATNES_BUILD_PPU_DEMO=ON`. Instructions for the web are in [web/README.md](../web/README.md).

## 2. Draw line by line and publish complete frames

- [x] Draw the scrolling test pattern line by line into a CPU work buffer. Each new frame moves the pattern exactly one pixel. At simulated vblank the buffers swap and the finished frame gets a new frame number.
- [x] Update the texture with one `glTexSubImage2D` per new finished frame that is shown. When the same frame is redrawn, the texture is reused. No transfer per line and no pixel copies via JavaScript.
- [x] **Verified:** `mls-unit-test` covers the buffer swap and the movement. An SDL/OpenGL test checked the upload counter and that unfinished pixels never become visible. The pattern moves in Chromium and the example ROM still works.

For now the test pattern uses a simple clock at roughly 60 frames/s. Frame pacing is synced to the display in the next step.

## 3. Measure and tune frame pacing

- [ ] Put frame scheduling in shared C++ code. **Default: no jitter.** Lock presentation to a stable display refresh rate or integer divisor with at most ±0.5 % speed adjustment; one new frame per refresh at 60 Hz, two presentations per frame at 120 Hz but one upload. By default the European games run on an NTSC machine (60.10 Hz) so this works without changing the game speed more than marginally; see F in the [game roadmap](sunsoft-roadmap.md).
- [ ] Add **PAL 50 Hz (original)** and exact NES speed as options, and as a fallback mode if the display rate is not stable. Pause when needed in a hidden tab and reset the time reference on resume, so the emulator does not try to catch up on the whole pause.
- [ ] Change only the ratio between emulated time and real time, not the internal CPU/PPU timing. Once audio exists, the audio output follows the speed adjustment through resampling.
- [ ] **Done when:** automated tests with simulated timestamps verify a smooth 60/120 Hz cadence, the fallback mode and a late callback. Then run the test pattern on real hardware and measure the time between presentation callbacks, repeated frames, skipped frame numbers and texture uploads separately. On the web the callback time is a measure of scheduling, not proof of when the frame was actually shown.

## 4. Hook up the PPU

- [ ] Let the PPU replace the test pattern as the image source. The PPU writes visible pixels according to its own timing and signals when a frame is finished at vblank. Keep the test pattern as a separate debug mode.
- [ ] **Done when:** a simple graphics test ROM shows the same picture on desktop and web, and the renderer does not need to know whether the pixels come from the PPU or the test pattern.
