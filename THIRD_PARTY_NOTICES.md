# Third-party notices

matnes itself is under the PolyForm Noncommercial License 1.0.0 (see
`LICENSE`). These parts have their own terms.

## Included in the source and the programs

### libretro.h (`lib/libretro/libretro.h`, used by the libretro core)

MIT license:

```text
Copyright (C) 2010-2024 The RetroArch team

Permission is hereby granted, free of charge,
to any person obtaining a copy of this software and associated documentation files (the "Software"),
to deal in the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software,
and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,
INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

### MMPX (`src/pixel_scaler.cpp`, `src/pixel_scaler_shaders.h`, the "rounded" pixel mode)

The rule set of `mmpx2x` follows MMPX by Morgan McGuire and Mara Gagiu
("MMPX Style-Preserving Pixel Art Magnification", Journal of Computer
Graphics Techniques 10(2), 2021), whose reference implementation is
published under the MIT license. matnes contains its own C++ and GLSL code
for those rules; the MIT notice is kept here because the rules follow the reference:

```text
Copyright (c) 2020 Morgan McGuire and Mara Gagiu

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

The "smooth" mode (`xbr2x` and its GLSL version) is matnes's own
implementation of the 2xBR edge rule as described by Hyllian (xBR family);
no xBR shader code is included.

## Parts of this project under other terms

- **CC0 1.0 (public domain dedication):** the TROM test programs in
  `examples/tests` (and the `TROM *.nes` files built from them), the pixel
  font (`tools/make_pixel_font.py`, `web/matnes-pixel.ttf`) and the
  compatibility scripts `tools/compat-*`, as marked in those files
  (`SPDX-License-Identifier: CC0-1.0`). Anyone may use them for any purpose.
- **Rostbit** (`examples/game`, `Rostbit.nes`): Copyright Mattias Lasersköld,
  all rights reserved. It may be distributed with matnes.

## Libraries the programs use

- **SDL2** (zlib license), **OpenGL ES** (Mesa on Linux: MIT; ANGLE in the
  Windows zip: BSD-3-Clause), **the C and C++ runtime** (glibc: LGPL;
  libstdc++ and libgcc: GPL with the GCC Runtime Library Exception; MinGW-w64
  runtime and winpthreads: permissive). The Linux packages use the system's
  copies. The Windows zip carries the DLLs, and their license files from
  MSYS2 are in `share/doc/matnes/third-party/`.
- **The web version** is compiled with Emscripten, whose runtime code
  (MIT / University of Illinois NCSA licenses) is part of `matnes.js` and
  `matnes.wasm`.
- **mls-unit-test** (MIT, Mattias Lasersköld) is used only to build the tests;
  it is not part of the programs.
