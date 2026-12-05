# Pixel smoothing

Presentation only: emulation, replays and hashes never see it.

| Mode | What |
|---|---|
| `sharp` (default) | The picture as it is. |
| `rounded` | MMPX 2x (McGuire & Gagiu 2021): rounds diagonals and curves, creates no new colours, drawn with nearest filtering. |
| `smooth` | 2xBR (Hyllian's edge rule): blends corners on diagonal edges 50/50, drawn with linear filtering. |

## How it is drawn

Each new emulated picture is uploaded as for sharp (256x240) and then scaled
once by a fragment shader into a 512x480 texture (render to texture, core in
OpenGL ES 2.0 / WebGL 1; src/pixel_scaler_shaders.h). That texture is drawn
like the plain picture (integer scale or fill, blending with the previous
picture). So:

- the CPU does the same work as for sharp: no scaling on the main thread,
  and the upload stays 256x240 per picture;
- the GPU does one 512x480 pass per new picture (not per refresh), whatever
  the display resolution;
- while blending, the picture shown so far becomes the previous one without
  being uploaded or scaled again.

The shaders follow the CPU code (src/pixel_scaler.cpp) rule by rule and give
exactly its pixels: colours are compared exactly, lumas and colour distances
are exact integers (this needs `highp` in fragment shaders). Without highp or
a usable framebuffer the renderer scales on the CPU instead (the earlier
design; x86 0.5 ms rounded, 1.8 ms smooth per picture; Pi 4 1.1 ms and
3.4 ms on the main thread, too slow for smooth there).

The slowness warning is a separate 256x20 texture drawn over the top of the
picture, uploaded only when its text changes; the game picture keeps its
normal path, so showing the warning costs nothing per refresh.

## Where to set it

- Native: pause menu row PIXELS, `--pixels sharp|rounded|smooth`, saved as
  `pixels ...` in display.txt (this computer). The exit log says
  `matnes: pixels MODE, 2x scaling on the GPU once per picture` (or the CPU
  fallback with its time).
- Web: Settings, "Pixels" (saved in the browser).
- `matnes-check bench` prints `pixels-ms-per-picture rounded X smooth Y`:
  the CPU reference code, for comparison.

## Tests

`test/pixel_scaler_test.cpp` (stairs, diagonals, text, symmetry, palette
exactness of MMPX) and the native CLI test: a screen snapshot per mode on the
ES 2.0 path, and the GPU's 2x picture read back and compared with the CPU
reference (`--screen-snapshot` prints `N of 245760 scaled pixels differ`;
must be 0). Licences: THIRD_PARTY_NOTICES.md.
