# Pixel smoothing

Presentation only: emulation, replays and hashes never see it.

| Mode | What | Cost |
|---|---|---|
| `sharp` (default) | The picture as it is. | None. |
| `rounded` | MMPX 2x (McGuire & Gagiu 2021): rounds diagonals and curves, creates no new colours, drawn with nearest filtering. | x86: 0.5 ms per picture (CPU). |
| `smooth` | 2xBR (Hyllian's edge rule): blends corners on diagonal edges 50/50, drawn with linear filtering. | x86: 1.8 ms per picture (CPU). |

Each new emulated picture is scaled once, on the CPU, to 512x480 in
`ScreenRenderer` (src/pixel_scaler.*); the 2x texture is then drawn like the
plain picture (integer scale or fill, blending with the previous picture).
The cost does not depend on the display resolution and needs only OpenGL ES
2.0 / WebGL 1.

- Native: pause menu row PIXELS, `--pixels sharp|rounded|smooth`, saved as
  `pixels ...` in display.txt (this computer). The presentation log line
  `matnes: pixels MODE, last 2x scaling X ms per picture (CPU)` shows the
  cost.
- Web: Settings, "Pixels" (saved in the browser).
- `matnes-check bench` prints `pixels-ms-per-picture rounded X smooth Y`
  for the last picture of the run.

Tests: `test/pixel_scaler_test.cpp` (stairs, diagonals, text, symmetry,
palette exactness of MMPX) and the native CLI test (a screen snapshot per
mode on the ES 2.0 path). Licences: THIRD_PARTY_NOTICES.md.
