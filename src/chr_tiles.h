#pragma once

#include "png_indexed.h"
#include <array>
#include <cstdint>
#include <string>

namespace matnes {
// NES pattern tiles: 16 bytes per 8x8 tile, eight bytes of bit plane 0 (bit 0
// of each pixel index) followed by eight bytes of plane 1, leftmost pixel in
// bit 7. Pixel values are palette indices 0..3.
std::array<uint8_t, 16> encodeChrTile(const std::array<uint8_t, 64> &pixels);

// Converts an indexed image to CHR data: tiles are read left to right, top to
// bottom in 8x8 cells. A 128x128 image (16x16 tiles) is one 4 KiB pattern
// table; 128x256 fills both (8 KiB). Width must be a multiple of 8 up to 128,
// height a multiple of 8, at most 512 tiles, and every pixel index 0..3.
std::string encodeChr(const IndexedImage &image);
} // namespace matnes
