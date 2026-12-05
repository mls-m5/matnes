#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace matnes {
// Indexed (8-bit palette) PNG writer for the graphics-analysis dumps. Index
// 0-63 is the NES colour with that number (matnes' generated palette); index
// 64 (transparentIndex) is fully transparent. The image data is stored in
// uncompressed deflate blocks: no compression library, files stay small
// enough for sprite sheets and level maps (one byte per pixel).
constexpr uint8_t pngTransparentIndex = 64;

std::string encodeNesPng(unsigned width, unsigned height, const std::vector<uint8_t> &indices);
// Writes through a temporary file and a rename; throws std::runtime_error.
void writeNesPng(const std::string &path, unsigned width, unsigned height, const std::vector<uint8_t> &indices);
} // namespace matnes
