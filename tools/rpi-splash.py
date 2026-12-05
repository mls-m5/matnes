#!/usr/bin/env python3
"""Draws the Raspberry Pi boot splash images (packaging/rpi/plymouth/matnes/)
from the project's own pixel font (examples/tests/font.png). Needs Pillow;
the PNGs are committed, so the image build does not run this.

    python3 tools/rpi-splash.py
"""
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "packaging/rpi/plymouth/matnes"
SCALE = 8                      # One art pixel = 8x8 screen pixels (1080p and 720p).
GOLD = (252, 188, 60, 255)     # The pause menu's frame colour.
SHADOW = (152, 72, 8, 255)
BLUE = (40, 64, 152, 255)      # The menu's highlight bar.


def glyph(font, char):
    code = ord(char)
    x, y = (code % 16) * 8, (code // 16 - 2) * 8   # The sheet starts at ' ' ($20).
    return [[font.getpixel((x + i, y + j)) != 0 for i in range(8)] for j in range(8)]


def logo(font, text):
    width, height = len(text) * 8 + 1, 9
    art = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    for n, char in enumerate(text):
        bits = glyph(font, char)
        for j in range(8):
            for i in range(8):
                if bits[j][i]:
                    art.putpixel((n * 8 + i + 1, j + 1), SHADOW)  # Drop shadow first.
    for n, char in enumerate(text):
        bits = glyph(font, char)
        for j in range(8):
            for i in range(8):
                if bits[j][i]:
                    art.putpixel((n * 8 + i, j), GOLD)
    return art.resize((width * SCALE, height * SCALE), Image.NEAREST)


def dot(colour, size=2):
    art = Image.new("RGBA", (size, size), colour)
    return art.resize((size * SCALE, size * SCALE), Image.NEAREST)


def main():
    font = Image.open(ROOT / "examples/tests/font.png")
    OUT.mkdir(parents=True, exist_ok=True)
    logo(font, "MATNES").save(OUT / "logo.png", optimize=True)
    dot(GOLD).save(OUT / "dot-on.png", optimize=True)
    dot(SHADOW).save(OUT / "dot-mid.png", optimize=True)
    dot(BLUE).save(OUT / "dot-off.png", optimize=True)


if __name__ == "__main__":
    main()
