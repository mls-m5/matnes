#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace matnes {
// Minimal, dependency-free reader for palette (indexed) PNG files, enough for
// matnes-png2chr. Keeps the raw palette indices instead of converting to RGB,
// because the index is the NES colour slot. Supports bit depths 1/2/4/8, all
// five scanline filters and every deflate block type; rejects interlaced,
// non-indexed and corrupt images with a clear std::invalid_argument.
struct IndexedImage {
    unsigned width = 0;
    unsigned height = 0;
    std::vector<uint8_t> indices; // Row-major, width * height.
    std::size_t paletteSize = 0;
};

IndexedImage decodeIndexedPng(std::string_view file);

// RFC 1950/1951 zlib stream decoder (used by the PNG reader; tested separately).
std::string inflateZlib(std::string_view stream);
} // namespace matnes
