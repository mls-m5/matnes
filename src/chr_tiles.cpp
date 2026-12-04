#include "chr_tiles.h"

#include <stdexcept>

namespace matnes {
std::array<uint8_t, 16> encodeChrTile(const std::array<uint8_t, 64> &pixels) {
    std::array<uint8_t, 16> tile{};
    for (unsigned y = 0; y < 8; ++y) {
        for (unsigned x = 0; x < 8; ++x) {
            const uint8_t value = pixels[y * 8 + x];
            if (value > 3) throw std::invalid_argument("CHR pixel value above 3");
            const auto bit = static_cast<uint8_t>(0x80u >> x);
            if ((value & 1u) != 0) tile[y] |= bit;
            if ((value & 2u) != 0) tile[8 + y] |= bit;
        }
    }
    return tile;
}

std::string encodeChr(const IndexedImage &image) {
    if (image.width % 8 != 0 || image.height % 8 != 0 || image.width > 128) {
        throw std::invalid_argument("image is " + std::to_string(image.width) + "x" + std::to_string(image.height) +
                                    "; CHR needs a grid of 8x8 tiles at most 128 pixels (16 tiles) wide");
    }
    const unsigned columns = image.width / 8;
    const unsigned rows = image.height / 8;
    if (columns * rows > 512) throw std::invalid_argument("image holds more than 512 tiles (8 KiB of CHR)");
    for (unsigned y = 0; y < image.height; ++y) {
        for (unsigned x = 0; x < image.width; ++x) {
            const auto value = image.indices[static_cast<std::size_t>(y) * image.width + x];
            if (value > 3) {
                throw std::invalid_argument("pixel (" + std::to_string(x) + "," + std::to_string(y) + ") uses palette index " +
                                            std::to_string(value) + "; CHR tiles allow at most four colours (indices 0-3)");
            }
        }
    }
    std::string chr;
    chr.reserve(static_cast<std::size_t>(columns) * rows * 16);
    for (unsigned row = 0; row < rows; ++row) {
        for (unsigned column = 0; column < columns; ++column) {
            std::array<uint8_t, 64> pixels{};
            for (unsigned y = 0; y < 8; ++y) {
                for (unsigned x = 0; x < 8; ++x) {
                    pixels[y * 8 + x] = image.indices[static_cast<std::size_t>(row * 8 + y) * image.width + column * 8 + x];
                }
            }
            const auto tile = encodeChrTile(pixels);
            chr.append(tile.begin(), tile.end());
        }
    }
    return chr;
}
} // namespace matnes
