#include "chr_tiles.h"
#include "mls-unit-test/unittest.h"
#include "png_fixtures.h"

#include <string>
#include <vector>

namespace {
using namespace matnes;
constexpr uint8_t tile8[8][8] = {{0, 1, 2, 3, 0, 1, 2, 3}, {3, 3, 3, 3, 0, 0, 0, 0}, {1, 1, 1, 1, 1, 1, 1, 1},
                                 {2, 2, 2, 2, 2, 2, 2, 2}, {0, 0, 0, 0, 0, 0, 0, 0}, {1, 0, 1, 0, 1, 0, 1, 0},
                                 {2, 0, 2, 0, 2, 0, 2, 0}, {3, 0, 0, 0, 0, 0, 0, 3}};
// Hand-derived: plane 0 = bit 0 of each row, plane 1 = bit 1, leftmost pixel in bit 7.
const std::vector<uint8_t> tile8Chr = {0x55, 0xf0, 0xff, 0x00, 0x00, 0xaa, 0x00, 0x81,
                                       0x33, 0xf0, 0x00, 0xff, 0x00, 0x00, 0xaa, 0x81};

std::string errorOf(const std::string &png) {
    try {
        (void)encodeChr(decodeIndexedPng(png));
    } catch (const std::invalid_argument &error) {
        return error.what();
    }
    return "<no error>";
}
bool bytesEqual(const std::string &actual, const std::vector<uint8_t> &expected) {
    return actual == std::string(expected.begin(), expected.end());
}
} // namespace

TEST_SUIT_BEGIN(Chr)

TEST_CASE("A known 8x8 tile becomes exactly its 16 CHR bytes") {
    std::array<uint8_t, 64> pixels{};
    for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) pixels[y * 8 + x] = tile8[y][x];
    const auto tile = encodeChrTile(pixels);
    EXPECT_TRUE(std::vector<uint8_t>(tile.begin(), tile.end()) == tile8Chr);
    for (const auto *png : {&png_fixtures::tile8, &png_fixtures::stored, &png_fixtures::fixed}) {
        const auto image = decodeIndexedPng(*png);
        EXPECT_EQ(image.width, 8u);
        EXPECT_EQ(image.height, 8u);
        EXPECT_TRUE(bytesEqual(encodeChr(image), tile8Chr));
    }
}

TEST_CASE("Decoder handles all five filters and bit depths 1 4 8") {
    const auto filters = decodeIndexedPng(png_fixtures::filters); // Row y uses filter y.
    for (unsigned y = 0; y < 5; ++y) for (unsigned x = 0; x < 16; ++x) EXPECT_EQ(filters.indices[y * 16 + x], (x + y) % 4);
    const auto depth1 = decodeIndexedPng(png_fixtures::depth1);
    EXPECT_EQ(depth1.paletteSize, 2u);
    for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 16; ++x) EXPECT_EQ(depth1.indices[y * 16 + x], (x + y) % 2);
    const auto depth4 = decodeIndexedPng(png_fixtures::depth4);
    for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) EXPECT_EQ(depth4.indices[y * 8 + x], (x * y) % 4);
}

TEST_CASE("A 128x128 sheet (dynamic Huffman) becomes one 4 KiB pattern table in grid order") {
    const auto image = decodeIndexedPng(png_fixtures::sheet);
    EXPECT_EQ(image.width, 128u);
    for (unsigned y = 0; y < 128; ++y) {
        for (unsigned x = 0; x < 128; ++x) {
            EXPECT_EQ(image.indices[y * 128 + x], ((x / 8) + (y / 8) + (x * y / 7)) % 4);
        }
    }
    const auto chr = encodeChr(image);
    EXPECT_EQ(chr.size(), 4096u);
    // Tile 17 is grid cell (1,1); check one row of both planes independently.
    const unsigned tile = 17, row = 3;
    uint8_t plane0 = 0, plane1 = 0;
    for (unsigned x = 0; x < 8; ++x) {
        const unsigned px = 8 + x, py = 8 + row;
        const unsigned value = ((px / 8) + (py / 8) + (px * py / 7)) % 4;
        plane0 = static_cast<uint8_t>(plane0 | ((value & 1u) << (7 - x)));
        plane1 = static_cast<uint8_t>(plane1 | (((value >> 1) & 1u) << (7 - x)));
    }
    EXPECT_EQ(static_cast<uint8_t>(chr[tile * 16 + row]), plane0);
    EXPECT_EQ(static_cast<uint8_t>(chr[tile * 16 + 8 + row]), plane1);
}

TEST_CASE("Wrong colour count, size, format and corrupt data give clear errors") {
    EXPECT_TRUE(errorOf(png_fixtures::fivecolors).find("pixel (3,5) uses palette index 4") != std::string::npos);
    EXPECT_TRUE(errorOf(png_fixtures::odd).find("12x8") != std::string::npos);
    EXPECT_TRUE(errorOf(png_fixtures::rgb).find("indexed (palette) PNG") != std::string::npos);
    EXPECT_TRUE(errorOf(png_fixtures::interlaced).find("interlaced") != std::string::npos);
    EXPECT_TRUE(errorOf("GIF89a").find("not a PNG") != std::string::npos);
    auto badCrc = png_fixtures::tile8;
    badCrc[20] = static_cast<char>(badCrc[20] ^ 1); // Inside IHDR data.
    EXPECT_TRUE(errorOf(badCrc).find("bad CRC") != std::string::npos);
    auto truncated = png_fixtures::tile8.substr(0, 60);
    EXPECT_TRUE(errorOf(truncated) != "<no error>");
    IndexedImage tooWide{136, 8, std::vector<uint8_t>(136 * 8), 4};
    EXPECT_THROW(encodeChr(tooWide), std::invalid_argument);
    IndexedImage tooMany{128, 264, std::vector<uint8_t>(128 * 264), 4};
    EXPECT_THROW(encodeChr(tooMany), std::invalid_argument);
}

TEST_CASE("zlib inflate rejects corrupt streams") {
    EXPECT_THROW(inflateZlib(std::string("\x78\x9c", 2)), std::invalid_argument);
    EXPECT_THROW(inflateZlib(std::string("\x78\x9d\x03\x00\x00\x00\x00\x01", 8)), std::invalid_argument); // Header check.
    // Stored block "hi" with a wrong Adler-32.
    EXPECT_THROW(inflateZlib(std::string("\x78\x01\x01\x02\x00\xfd\xffhi\x00\x00\x00\x00", 13)), std::invalid_argument);
    EXPECT_EQ(inflateZlib(std::string("\x78\x01\x01\x02\x00\xfd\xffhi\x01\x3b\x00\xd2", 13)), std::string("hi"));
}

TEST_SUIT_END
