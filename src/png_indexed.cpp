#include "png_indexed.h"

#include "board_profile.h" // crc32
#include "inflate.h"

#include <array>
#include <stdexcept>

namespace matnes {
namespace {
[[noreturn]] void fail(const std::string &message) { throw std::invalid_argument(message); }

uint32_t readBig32(std::string_view data, std::size_t at) {
    return (static_cast<uint32_t>(static_cast<uint8_t>(data[at])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(data[at + 1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(data[at + 2])) << 8) |
           static_cast<uint32_t>(static_cast<uint8_t>(data[at + 3]));
}

uint8_t paeth(int a, int b, int c) {
    const int p = a + b - c;
    const int pa = p > a ? p - a : a - p;
    const int pb = p > b ? p - b : b - p;
    const int pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return static_cast<uint8_t>(a);
    return static_cast<uint8_t>(pb <= pc ? b : c);
}
} // namespace


IndexedImage decodeIndexedPng(std::string_view file) {
    static constexpr std::string_view signature("\x89PNG\r\n\x1a\n", 8);
    if (file.substr(0, 8) != signature) fail("not a PNG file");
    std::size_t pos = 8;
    IndexedImage image;
    unsigned depth = 0;
    bool header = false;
    bool palette = false;
    bool end = false;
    std::string compressed;
    while (!end) {
        if (pos + 12 > file.size()) fail("PNG ends without IEND");
        const uint32_t length = readBig32(file, pos);
        if (length > file.size() - pos - 12) fail("PNG chunk exceeds file");
        const auto type = file.substr(pos + 4, 4);
        const auto data = file.substr(pos + 8, length);
        if (crc32(file.substr(pos + 4, 4 + length)) != readBig32(file, pos + 8 + length)) {
            fail("PNG chunk " + std::string(type) + " has a bad CRC");
        }
        pos += 12 + length;
        if (type == "IHDR") {
            if (length != 13) fail("bad IHDR");
            image.width = readBig32(data, 0);
            image.height = readBig32(data, 4);
            depth = static_cast<uint8_t>(data[8]);
            const auto colorType = static_cast<uint8_t>(data[9]);
            if (colorType != 3) fail("expected an indexed (palette) PNG, got colour type " + std::to_string(colorType));
            if (depth != 1 && depth != 2 && depth != 4 && depth != 8) fail("bad indexed PNG bit depth");
            if (data[10] != 0 || data[11] != 0) fail("unsupported PNG compression or filter method");
            if (data[12] != 0) fail("interlaced PNGs are not supported");
            if (image.width == 0 || image.height == 0 || image.width > 4096 || image.height > 4096) fail("PNG size outside 1..4096");
            header = true;
        } else if (type == "PLTE") {
            if (length == 0 || length % 3 != 0) fail("bad PLTE chunk");
            image.paletteSize = length / 3;
            palette = true;
        } else if (type == "IDAT") {
            compressed.append(data);
        } else if (type == "IEND") {
            end = true;
        } else if ((static_cast<uint8_t>(type[0]) & 0x20) == 0) {
            fail("unsupported critical PNG chunk " + std::string(type));
        }
    }
    if (!header) fail("PNG lacks IHDR");
    if (!palette) fail("indexed PNG lacks PLTE");
    const std::string raw = inflateZlib(compressed);
    const std::size_t stride = (static_cast<std::size_t>(image.width) * depth + 7) / 8;
    if (raw.size() != (stride + 1) * image.height) fail("PNG image data has the wrong size");
    std::vector<uint8_t> previous(stride, 0);
    std::vector<uint8_t> row(stride);
    image.indices.resize(static_cast<std::size_t>(image.width) * image.height);
    for (unsigned y = 0; y < image.height; ++y) {
        const std::size_t base = y * (stride + 1);
        const auto filter = static_cast<uint8_t>(raw[base]);
        for (std::size_t i = 0; i < stride; ++i) {
            const int x = static_cast<uint8_t>(raw[base + 1 + i]);
            const int a = i > 0 ? row[i - 1] : 0; // Indexed images have one byte per pixel step.
            const int b = previous[i];
            const int c = i > 0 ? previous[i - 1] : 0;
            int value = 0;
            switch (filter) {
            case 0: value = x; break;
            case 1: value = x + a; break;
            case 2: value = x + b; break;
            case 3: value = x + (a + b) / 2; break;
            case 4: value = x + paeth(a, b, c); break;
            default: fail("bad PNG filter type " + std::to_string(filter));
            }
            row[i] = static_cast<uint8_t>(value);
        }
        for (unsigned x = 0; x < image.width; ++x) {
            const std::size_t bit = static_cast<std::size_t>(x) * depth;
            const unsigned shift = 8 - depth - static_cast<unsigned>(bit % 8);
            const auto index = static_cast<uint8_t>((row[bit / 8] >> shift) & ((1u << depth) - 1u));
            if (index >= image.paletteSize) fail("pixel uses an index outside the palette");
            image.indices[static_cast<std::size_t>(y) * image.width + x] = index;
        }
        previous.swap(row);
    }
    return image;
}
} // namespace matnes
