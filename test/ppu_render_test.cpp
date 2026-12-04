#include "machine.h"
#include "mls-unit-test/unittest.h"
#include "nes_ppu.h"

#include <memory>
#include <utility>
#include <vector>

namespace {
using namespace matnes;

// Scroll arithmetic used by the renderer.
static_assert(incrementCoarseX(0x001f) == 0x0400);                 // Wraps into the next nametable.
static_assert(incrementCoarseX(0x041f) == 0x0000);
static_assert(incrementFineY(0x0000) == 0x1000);
static_assert(incrementFineY(0x73a0) == 0x0800);                   // Row 29 -> 0, switch vertical nametable.
static_assert(incrementFineY(0x73e0) == 0x0000);                   // Row 31 (attributes) -> 0, no switch.
static_assert(copyHorizontal(0x7fff, 0x0000) == 0x7be0);
static_assert(copyVertical(0x7fff, 0x0000) == 0x041f);
static_assert(attributeAddress(0x0000) == 0x23c0 && attributeAddress(0x0c3f) == 0x2fc7);
static_assert(attributeQuadrant(0xe4, 0x0000) == 0 && attributeQuadrant(0xe4, 0x0002) == 1);
static_assert(attributeQuadrant(0xe4, 0x0040) == 2 && attributeQuadrant(0xe4, 0x0042) == 3);

constexpr uint64_t ntscFrame = 341ull * 262ull;
constexpr uint64_t palFrame = 341ull * 312ull;
static_assert(ntscFrame == 89342 && palFrame == 106392);

cartrige::RomData nrom(bool vertical = false) {
    cartrige::RomData rom;
    rom.header.flags6 = vertical ? 1 : 0;
    rom.progRomData.assign(cartrige::romUnits, 0);
    return rom;
}

// A bare PPU on a cartridge, clocked dot by dot without a CPU.
struct Bench {
    std::unique_ptr<Cartridge> cartridge;
    NesPpu ppu;
    explicit Bench(cartrige::RomData rom, const TimingProfile &timing = ntscTiming,
                   std::optional<ExplicitProfile> profile = std::nullopt) {
        cartridge = profile ? std::make_unique<Cartridge>(std::move(rom), *profile)
                            : std::make_unique<Cartridge>(std::move(rom));
        ppu.attachCartridge(*cartridge);
        ppu.setTiming(timing);
    }
    void dot() { ppu.clockDot(*cartridge); }
    uint64_t runTo(int line, int dot) {
        uint64_t dots = 0;
        do {
            this->dot();
            ++dots;
        } while (ppu.scanline() != line || ppu.dot() != dot);
        return dots;
    }
    void address(uint16_t a) {
        ppu.writeRegister(6, static_cast<uint8_t>(a >> 8));
        ppu.writeRegister(6, static_cast<uint8_t>(a));
    }
    void fill(uint16_t a, uint8_t value, unsigned count) {
        address(a);
        for (unsigned i = 0; i < count; ++i) ppu.writeRegister(7, value);
    }
    void poke(uint16_t a, uint8_t value) { fill(a, value, 1); }
    void scrollTo(uint8_t control, uint8_t x, uint8_t y) {
        ppu.writeRegister(0, control);
        ppu.writeRegister(5, x);
        ppu.writeRegister(5, y);
    }
    void renderFrames(unsigned count) {
        for (unsigned i = 0; i < count; ++i) runTo(NesPpu::vblankLine, 2);
    }
};

// Tile 1: left pixel colour 1 on every row. Tile 2: all pixels colour 1.
void loadTiles(Bench &b) {
    for (uint16_t row = 0; row < 8; ++row) {
        b.poke(static_cast<uint16_t>(0x10 + row), 0x80);
        b.poke(static_cast<uint16_t>(0x20 + row), 0xff);
    }
}
}

TEST_SUIT_BEGIN(PpuRender)

TEST_CASE("Generated palette has the right hues for reference colours") {
    const auto &rgb = nesRgbPalette();
    const auto dominant = [&](uint8_t index) {
        const auto &c = rgb[index];
        return c[0] >= c[1] && c[0] >= c[2] ? 0 : (c[1] >= c[2] ? 1 : 2);
    };
    EXPECT_EQ(dominant(0x16), 0); // Red.
    EXPECT_EQ(dominant(0x27), 0); // Orange.
    EXPECT_EQ(dominant(0x1a), 1); // Green.
    EXPECT_EQ(dominant(0x2a), 1);
    EXPECT_EQ(dominant(0x01), 2); // Blue.
    EXPECT_EQ(dominant(0x21), 2);
    EXPECT_TRUE(rgb[0x0f] == (ScreenFrames::Pixel{0, 0, 0, 255}));
    EXPECT_TRUE(rgb[0x30] == (ScreenFrames::Pixel{255, 255, 255, 255}));
    EXPECT_TRUE(rgb[0x00][0] == rgb[0x00][1] && rgb[0x00][1] == rgb[0x00][2]); // Greys stay grey.
}

TEST_CASE("NTSC frames are 89342/89341 dots with rendering on and 89342 with it off") {
    Bench on(nrom());
    on.ppu.writeRegister(1, 0x08);
    on.runTo(0, 0);
    const uint64_t first = on.runTo(0, 0);
    const uint64_t second = on.runTo(0, 0);
    EXPECT_EQ(first + second, 2 * ntscFrame - 1);
    EXPECT_TRUE((first == ntscFrame - 1 && second == ntscFrame) || (first == ntscFrame && second == ntscFrame - 1));

    Bench off(nrom());
    off.runTo(0, 0);
    EXPECT_EQ(off.runTo(0, 0), ntscFrame);
    EXPECT_EQ(off.runTo(0, 0), ntscFrame);
}

TEST_CASE("PAL frames are 312 lines of 341 dots every frame, rendering or not") {
    for (uint8_t mask : {uint8_t{0x00}, uint8_t{0x18}}) {
        Bench pal(nrom(), palTiming);
        pal.ppu.writeRegister(1, mask);
        EXPECT_EQ(pal.ppu.preRenderLine(), 311);
        pal.runTo(0, 0);
        EXPECT_EQ(pal.runTo(0, 0) + pal.runTo(0, 0), 2 * palFrame); // 212784.
    }
}

TEST_CASE("Vblank sets on 241:1 and clears on the pre-render line's dot 1 in both regions") {
    for (const TimingProfile *timing : {&ntscTiming, &palTiming}) {
        Bench b(nrom(), *timing);
        b.runTo(NesPpu::vblankLine, 1);
        EXPECT_EQ((b.ppu.status() & 0x80), 0);
        const uint64_t published = b.ppu.frameNumber();
        b.dot();
        EXPECT_EQ((b.ppu.status() & 0x80), 0x80);
        EXPECT_EQ(b.ppu.frameNumber(), published + 1); // One publish per picture.
        b.ppu.setStatusForTest(0xe0);
        b.runTo(timing->scanlines - 1, 1);
        EXPECT_EQ((b.ppu.status() & 0xe0), 0xe0);
        b.dot();
        EXPECT_EQ((b.ppu.status() & 0xe0), 0);
        EXPECT_EQ(b.ppu.frameNumber(), published + 1);
    }
}

TEST_CASE("NMI is CTRL.7 AND vblank, from the second dot after the flag, including enabling it inside vblank") {
    Bench b(nrom());
    b.ppu.writeRegister(0, 0x80);
    b.runTo(NesPpu::vblankLine, 2); // Flag set by dot 241:1.
    EXPECT_EQ((b.ppu.status() & 0x80), 0x80);
    EXPECT_TRUE(!b.ppu.nmiAsserted());
    b.dot();
    EXPECT_TRUE(!b.ppu.nmiAsserted());
    b.dot();                          // Two dots after the flag.
    EXPECT_TRUE(b.ppu.nmiAsserted());
    b.ppu.writeRegister(0, 0x00);
    EXPECT_TRUE(!b.ppu.nmiAsserted());
    b.ppu.writeRegister(0, 0x80);     // Enabling inside vblank asserts at once.
    EXPECT_TRUE(b.ppu.nmiAsserted());
    b.ppu.readRegister(2);
    EXPECT_TRUE(!b.ppu.nmiAsserted());
}

TEST_CASE("Reading PPUSTATUS just before 241:1 suppresses that frame's flag and NMI; inside the delay only the NMI") {
    Bench early(nrom());
    early.ppu.writeRegister(0, 0x80);
    early.runTo(NesPpu::vblankLine, 1);
    EXPECT_EQ((early.ppu.readRegister(2) & 0x80), 0);
    for (int i = 0; i < 10; ++i) {
        early.dot();
        EXPECT_TRUE(!early.ppu.nmiAsserted());
    }
    EXPECT_EQ((early.ppu.status() & 0x80), 0);
    early.runTo(0, 0);
    early.runTo(NesPpu::vblankLine, 2);
    EXPECT_EQ((early.ppu.status() & 0x80), 0x80); // The next frame is normal.

    Bench late(nrom());
    late.ppu.writeRegister(0, 0x80);
    late.runTo(NesPpu::vblankLine, 3);
    EXPECT_EQ((late.ppu.readRegister(2) & 0x80), 0x80); // Flag read back as set...
    late.dot();
    late.dot();
    EXPECT_TRUE(!late.ppu.nmiAsserted());               // ...but no NMI.
}

TEST_CASE("CPU NMI handler counts every frame; frame length in CPU cycles follows the region") {
    for (Region region : {Region::Ntsc, Region::Pal}) {
        auto rom = nrom();
        const std::vector<uint8_t> code = {0xa9, 0x80, 0x8d, 0x00, 0x20, 0x4c, 0x05, 0xc0}; // NMI on; JMP *
        for (std::size_t i = 0; i < code.size(); ++i) rom.progRomData[i] = static_cast<char>(code[i]);
        rom.progRomData[0x10] = static_cast<char>(0xe6); // NMI: INC $10; RTI
        rom.progRomData[0x11] = 0x10;
        rom.progRomData[0x12] = 0x40;
        rom.progRomData[0x3ffa] = 0x10;
        rom.progRomData[0x3ffb] = static_cast<char>(0xc0);
        rom.progRomData[0x3ffc] = 0x00;
        rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
        Machine machine(std::move(rom), region);
        EXPECT_TRUE(machine.runUntilFrame(200000));
        const uint64_t start = machine.clocks().cpuCycles;
        EXPECT_TRUE(machine.runUntilFrame(200000));
        const uint64_t length = machine.clocks().cpuCycles - start;
        EXPECT_TRUE(machine.runUntilFrame(200000));
        EXPECT_TRUE(machine.runUntilFrame(200000));
        for (int i = 0; i < 50; ++i) machine.tickCpuCycle();
        EXPECT_EQ(machine.peek(0x10).value(), 4);
        if (region == Region::Ntsc) {
            EXPECT_TRUE(length == 29780 || length == 29781); // 89342 / 3
        } else {
            EXPECT_TRUE(length == 33247 || length == 33248); // 106392 / 3.2
        }
    }
}

TEST_CASE("Own tile: low plane 80 high plane 00 gives colour 1 then backdrop") {
    Bench b(nrom());
    loadTiles(b);
    b.fill(0x2000, 0x01, 960);
    b.poke(0x3f00, 0x0f);
    b.poke(0x3f01, 0x16);
    b.scrollTo(0x00, 0, 0);
    b.ppu.writeRegister(1, 0x0a); // Background on, including the left 8 pixels.
    b.renderFrames(2);
    EXPECT_EQ(b.ppu.completedIndex(0, 0), 0x16);
    EXPECT_EQ(b.ppu.completedIndex(1, 0), 0x0f);
    EXPECT_EQ(b.ppu.completedIndex(8, 0), 0x16);
    EXPECT_EQ(b.ppu.completedIndex(255, 239), 0x0f);
    EXPECT_EQ(b.ppu.completedIndex(248, 239), 0x16);
    const auto &rgb = nesRgbPalette();
    EXPECT_TRUE(b.ppu.frames().completed()[0] == rgb[0x16]);
    b.ppu.writeRegister(1, 0x08); // Left 8 pixels clipped to backdrop.
    b.renderFrames(1);
    EXPECT_EQ(b.ppu.completedIndex(0, 0), 0x0f);
    EXPECT_EQ(b.ppu.completedIndex(8, 0), 0x16);
}

TEST_CASE("Attribute quadrants select the palette per 16x16 area") {
    Bench b(nrom());
    loadTiles(b);
    b.fill(0x2000, 0x02, 960);
    b.fill(0x23c0, 0x00, 64);
    b.poke(0x23c0, 0xe4); // TL 0, TR 1, BL 2, BR 3.
    b.poke(0x3f01, 0x01);
    b.poke(0x3f05, 0x05);
    b.poke(0x3f09, 0x09);
    b.poke(0x3f0d, 0x0d);
    b.scrollTo(0x00, 0, 0);
    b.ppu.writeRegister(1, 0x0a);
    b.renderFrames(2);
    EXPECT_EQ(b.ppu.completedIndex(0, 0), 0x01);
    EXPECT_EQ(b.ppu.completedIndex(16, 0), 0x05);
    EXPECT_EQ(b.ppu.completedIndex(0, 16), 0x09);
    EXPECT_EQ(b.ppu.completedIndex(31, 31), 0x0d);
    EXPECT_EQ(b.ppu.completedIndex(32, 0), 0x01); // Next attribute byte is 0.
}

TEST_CASE("Fine and coarse X scroll cross into the next nametable") {
    Bench b(nrom(true)); // Vertical mirroring: $2000 and $2400 are different pages.
    loadTiles(b);
    b.fill(0x2400, 0x02, 960); // $2000 stays tile 0 (blank).
    b.poke(0x3f00, 0x0f);
    b.poke(0x3f01, 0x01);
    b.scrollTo(0x00, 0xfc, 0); // Coarse X 31, fine X 4.
    b.ppu.writeRegister(1, 0x0a);
    b.renderFrames(2);
    EXPECT_EQ(b.ppu.completedIndex(3, 0), 0x0f);
    EXPECT_EQ(b.ppu.completedIndex(4, 0), 0x01);
    EXPECT_EQ(b.ppu.completedIndex(255, 100), 0x01);
    b.scrollTo(0x01, 0x00, 0); // Base nametable $2400 through PPUCTRL.
    b.renderFrames(1);
    EXPECT_EQ(b.ppu.completedIndex(0, 0), 0x01);
}

TEST_CASE("A CHR bank switch at a known dot changes the following scanlines only") {
    cartrige::RomData rom;
    rom.header.flags6 = 0x50;
    rom.header.flags7 = 0x40; // Mapper 69.
    rom.progRomData.assign(4 * 8192, 0);
    rom.charRomData.assign(8 * 1024, 0);
    std::fill(rom.charRomData.begin() + 1024, rom.charRomData.begin() + 2048, static_cast<char>(0xff));
    Bench b(std::move(rom), ntscTiming, ExplicitProfile{BoardType::Fme7, Region::Ntsc});
    b.poke(0x3f00, 0x0f);
    b.poke(0x3f03, 0x16); // Both planes set -> colour 3.
    b.scrollTo(0x00, 0, 0);
    b.ppu.writeRegister(1, 0x0a);
    b.renderFrames(1);
    b.runTo(99, 300); // After line 99's fetches, before line 100's first tiles.
    b.cartridge->write(0x8000, 0x00);
    b.cartridge->write(0xa000, 0x01); // PPU $0000..03FF -> CHR bank 1.
    b.renderFrames(1);
    EXPECT_EQ(b.ppu.completedIndex(5, 99), 0x0f);
    EXPECT_EQ(b.ppu.completedIndex(5, 100), 0x16);
    EXPECT_EQ(b.ppu.completedIndex(255, 239), 0x16);
}

TEST_CASE("Rendering off shows the backdrop; the default Machine uses the real PPU") {
    Bench b(nrom());
    b.poke(0x3f00, 0x21);
    b.poke(0x3f05, 0x2c);
    b.address(0x2000); // v outside the palette: the backdrop $3F00 is shown.
    b.renderFrames(1);
    EXPECT_EQ(b.ppu.completedIndex(100, 100), 0x21);
    b.address(0x3f05); // v inside the palette: that entry is shown instead.
    b.renderFrames(1);
    EXPECT_EQ(b.ppu.completedIndex(100, 100), 0x2c);
    Machine machine(nrom());
    EXPECT_TRUE(dynamic_cast<const NesPpu *>(&machine.ppuClock()) != nullptr);
}

TEST_SUIT_END
