#include "level_map.h"
#include "mls-unit-test/unittest.h"
#include "nes_ppu.h"
#include "png_indexed.h"
#include "png_writer.h"
#include "sprite_dump.h"

#include <memory>
#include <vector>

namespace {
using namespace matnes;

cartrige::RomData nrom() {
    cartrige::RomData rom;
    rom.progRomData.assign(cartrige::romUnits, 0);
    rom.progRomData[0] = 0x4c; // JMP $C000
    rom.progRomData[2] = static_cast<char>(0xc0);
    rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
    return rom;
}

// A PPU on its own (CHR RAM), driven dot by dot as in ppu_sprites_test.
struct Bench {
    std::unique_ptr<Cartridge> cartridge;
    NesPpu ppu;
    Bench() {
        cartridge = std::make_unique<Cartridge>(nrom());
        ppu.attachCartridge(*cartridge);
        ppu.setTiming(ntscTiming);
        // Tile 1: left column only (colour 1). Tile 2: solid colour 1. Tile 3: solid colour 3.
        for (uint16_t row = 0; row < 8; ++row) {
            poke(static_cast<uint16_t>(0x10 + row), 0x80);
            poke(static_cast<uint16_t>(0x20 + row), 0xff);
            poke(static_cast<uint16_t>(0x30 + row), 0xff);
            poke(static_cast<uint16_t>(0x38 + row), 0xff);
        }
        poke(0x3f00, 0x0f);
        poke(0x3f01, 0x01);
        poke(0x3f11, 0x11);
        poke(0x3f13, 0x13);
        poke(0x3f15, 0x15);
        for (uint8_t i = 0; i < 64; ++i) sprite(i, 0xff, 0, 0, 0);
    }
    void runTo(int line, int d) {
        do ppu.clockDot(*cartridge); while (ppu.scanline() != line || ppu.dot() != d);
    }
    void poke(uint16_t a, uint8_t value) {
        ppu.writeRegister(6, static_cast<uint8_t>(a >> 8));
        ppu.writeRegister(6, static_cast<uint8_t>(a));
        ppu.writeRegister(7, value);
    }
    void sprite(uint8_t index, uint8_t y, uint8_t tile, uint8_t attributes, uint8_t x) {
        ppu.writeRegister(3, static_cast<uint8_t>(index * 4));
        for (uint8_t value : {y, tile, attributes, x}) ppu.writeRegister(4, value);
    }
    // Background tiles 0-3 in a pattern chosen by `seed` (tile 0 shows the backdrop).
    void fillNametables(unsigned seed, bool inverted = false) {
        ppu.writeRegister(6, 0x20);
        ppu.writeRegister(6, 0x00);
        for (unsigned i = 0; i < 2048; ++i) {
            const unsigned inTable = i % 1024;
            uint32_t mix = (inTable * 0x9e3779b1u) ^ (seed * 0x85ebca6bu);
            mix ^= mix >> 15;
            mix *= 0x2c1b3c6du;
            mix ^= mix >> 12;
            const auto tile = static_cast<uint8_t>(inverted ? 3u - (mix & 3u) : mix & 3u);
            ppu.writeRegister(7, inTable >= 960 ? 0 : tile);
        }
    }
    // One picture scrolled to (x, 0); lines from `split` on use x, earlier ones 0.
    void scrolledPicture(unsigned x, int split) {
        ppu.writeRegister(0, 0);
        ppu.writeRegister(5, 0);
        ppu.writeRegister(5, 0);
        ppu.writeRegister(1, 0x0a);
        runTo(split, 0);
        ppu.writeRegister(0, static_cast<uint8_t>((x >> 8) & 1));
        ppu.writeRegister(5, static_cast<uint8_t>(x));
        ppu.writeRegister(5, 0);
        runTo(NesPpu::vblankLine, 2);
    }
    void picture(uint8_t mask = 0x1e) {
        ppu.writeRegister(0, 0);
        ppu.writeRegister(5, 0);
        ppu.writeRegister(5, 0);
        ppu.writeRegister(1, mask);
        runTo(NesPpu::vblankLine, 2);
    }
};
} // namespace

TEST_SUIT_BEGIN(GraphicsDump)

TEST_CASE("PNG writer: indexed NES colours with a transparent index, readable by the PNG reader") {
    std::vector<uint8_t> pixels(300 * 3, pngTransparentIndex);
    pixels[0] = 0x0f;
    pixels[299] = 0x30;
    pixels[300 * 3 - 1] = 0x16;
    const IndexedImage image = decodeIndexedPng(encodeNesPng(300, 3, pixels));
    EXPECT_EQ(image.width, 300u);
    EXPECT_EQ(image.height, 3u);
    EXPECT_EQ(image.paletteSize, 65u);
    EXPECT_TRUE(image.indices == pixels);
}

TEST_CASE("Sprite dump groups touching sprites, keeps each shape and palette once, never changes the picture") {
    Bench plain, observed;
    SpriteDumper dumper{std::filesystem::path{}};
    observed.ppu.setObserver(&dumper);
    for (Bench *b : {&plain, &observed}) {
        b->sprite(3, 40, 2, 0x00, 20); // Two solid tiles side by side: one composite.
        b->sprite(5, 40, 3, 0x01, 28);
        b->sprite(9, 100, 1, 0x40, 200); // Alone; flipped: its column is on the right.
        b->picture();
        b->picture();
    }
    EXPECT_TRUE(plain.ppu.completedIndices() == observed.ppu.completedIndices());
    // First picture: both composites are new; the second repeats them.
    EXPECT_EQ(dumper.stats().pictures, 2u);
    EXPECT_EQ(dumper.stats().composites, 4u);
    EXPECT_EQ(dumper.stats().known, 2u);
    EXPECT_EQ(dumper.lastComposites().size(), 0u);

    observed.picture();
    observed.ppu.setObserver(nullptr);
    observed.picture();
    EXPECT_EQ(dumper.stats().pictures, 3u);

    // A palette change makes a new file with the same shape hash.
    SpriteDumper fresh{std::filesystem::path{}};
    Bench b;
    b.ppu.setObserver(&fresh);
    b.sprite(9, 100, 1, 0x40, 200);
    b.picture();
    b.picture();
    ASSERT_EQ(fresh.lastComposites().size(), 0u);
    EXPECT_EQ(fresh.stats().known, 1u);
    b.poke(0x3f11, 0x21);
    b.picture();
    b.picture();
    EXPECT_EQ(fresh.stats().known, 2u);
}

TEST_CASE("Sprite dump composites: size, colours, flips and OAM priority as drawn") {
    Bench b;
    SpriteDumper dumper{std::filesystem::path{}};
    b.ppu.setObserver(&dumper);
    b.sprite(0, 50, 1, 0x40, 60);  // Column at x=67 (flipped), palette 4.
    b.sprite(1, 50, 3, 0x01, 64);  // Solid colour 3 of palette 5, overlapping: sprite 0 wins at x=67.
    b.sprite(2, 58, 2, 0x00, 64);  // Touches sprite 1 from below.
    b.picture();
    ASSERT_EQ(dumper.lastComposites().size(), 1u);
    const auto &c = dumper.lastComposites()[0];
    EXPECT_EQ(c.width, 12u);  // x 60..71
    EXPECT_EQ(c.height, 16u); // lines 51..66
    const auto at = [&](unsigned x, unsigned y) { return c.indices[y * c.width + x]; };
    EXPECT_EQ(at(0, 0), pngTransparentIndex);
    EXPECT_EQ(at(7, 0), 0x11);  // Sprite 0's flipped column.
    EXPECT_EQ(at(4, 0), 0x00);  // Sprite 1: colour 3 of palette 5 = $3F17, still 0.
    EXPECT_EQ(at(4, 8), 0x11);  // Sprite 2: colour 1 of palette 4.
    EXPECT_EQ(at(0, 8), pngTransparentIndex);
    EXPECT_TRUE(c.json.find("\"hflip\": true") != std::string::npos);
    EXPECT_TRUE(c.json.find("\"firstPicture\": 0") != std::string::npos);
}

TEST_CASE("Sprite dump skips a composite whose sprite lost rows to the eight-per-line limit") {
    Bench b;
    SpriteDumper dumper{std::filesystem::path{}};
    b.ppu.setObserver(&dumper);
    for (uint8_t i = 0; i < 8; ++i) b.sprite(i, 50, 2, 0, static_cast<uint8_t>(i * 20));
    b.sprite(8, 54, 2, 0, 200); // Its first four rows share lines with eight others.
    b.picture();
    // Sprites 0-7 are complete and separate; the ninth only has its last rows.
    EXPECT_EQ(dumper.stats().composites, 8u);
    EXPECT_EQ(dumper.stats().known, 1u); // All eight look the same.
}

TEST_CASE("Level map: follows the scroll past two screens, drops a split-off status bar, never changes the picture") {
    Bench plain, observed;
    LevelMapper::Options options;
    options.minPictures = 10;
    LevelMapper mapper{std::filesystem::path{}, options};
    observed.ppu.setObserver(&mapper);
    for (Bench *b : {&plain, &observed}) {
        b->fillNametables(5);
        b->runTo(NesPpu::vblankLine, 2);
        for (unsigned f = 0; f < 200; ++f) b->scrolledPicture(f * 3, 32); // 600 pixels: past 512.
    }
    EXPECT_TRUE(plain.ppu.completedIndices() == observed.ppu.completedIndices());
    mapper.finish();
    ASSERT_EQ(mapper.sections().size(), 1u);
    const auto &map = mapper.sections()[0];
    EXPECT_EQ(map.width, 256u + 199u * 3u);
    // Lines 0-32 (status bar: split, applied from line 33) leave nothing.
    EXPECT_EQ(map.height, 240u - 33u);
    EXPECT_EQ(map.firstPicture, 1u); // Picture 0 was blank (rendering off).
    // The map repeats with the nametables every 512 pixels.
    for (unsigned y = 0; y < map.height; y += 13) {
        for (unsigned x = 0; x + 512 < map.width; x += 7) {
            EXPECT_EQ(map.indices[y * map.width + x], map.indices[y * map.width + x + 512]);
        }
    }
}

TEST_CASE("Level map: a room change at the same scroll starts a new section; short ones are dropped") {
    Bench b;
    LevelMapper::Options options;
    options.minPictures = 10;
    LevelMapper mapper{std::filesystem::path{}, options};
    b.ppu.setObserver(&mapper);
    b.fillNametables(5);
    for (unsigned f = 0; f < 20; ++f) b.scrolledPicture(f, 0);
    b.fillNametables(5, true); // Same scroll, other room.
    for (unsigned f = 0; f < 15; ++f) b.scrolledPicture(20 + f, 0);
    b.fillNametables(5);
    for (unsigned f = 0; f < 5; ++f) b.scrolledPicture(100, 0); // Too short to keep.
    mapper.finish();
    ASSERT_EQ(mapper.sections().size(), 2u);
    EXPECT_EQ(mapper.sections()[0].width, 256u + 19u);
    EXPECT_EQ(mapper.sections()[1].width, 256u + 14u);
    EXPECT_EQ(mapper.sections()[1].firstPicture, 20u);
}

TEST_SUIT_END
