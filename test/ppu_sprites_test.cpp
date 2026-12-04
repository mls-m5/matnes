#include "machine.h"
#include "mls-unit-test/unittest.h"
#include "nes_ppu.h"

#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace {
using namespace matnes;

// Sprite pattern addressing: 8x8 table from PPUCTRL bit 3, 8x16 from tile bit 0.
static_assert(spritePatternAddress(0x00, 0x02, 0x00, 3) == 0x0023);
static_assert(spritePatternAddress(0x08, 0x02, 0x00, 3) == 0x1023);
static_assert(spritePatternAddress(0x00, 0x02, 0x80, 0) == 0x0027);  // Vertical flip.
static_assert(spritePatternAddress(0x20, 0x03, 0x00, 0) == 0x1020);  // 8x16: tile 2 of $1000.
static_assert(spritePatternAddress(0x20, 0x03, 0x00, 9) == 0x1031);  // Bottom half: tile 3.
static_assert(spritePatternAddress(0x20, 0x02, 0x80, 0) == 0x0037);  // Flipped: bottom tile, last row.
static_assert(reverseBits(0x80) == 0x01 && reverseBits(0xc4) == 0x23);

cartrige::RomData nrom(const std::vector<uint8_t> &code = {0x4c, 0x00, 0xc0}) {
    cartrige::RomData rom;
    rom.progRomData.assign(cartrige::romUnits, 0);
    for (std::size_t i = 0; i < code.size(); ++i) rom.progRomData[i] = static_cast<char>(code[i]);
    rom.progRomData[0x3ffc] = 0x00;
    rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
    return rom;
}

struct Bench {
    std::unique_ptr<Cartridge> cartridge;
    NesPpu ppu;
    explicit Bench(const TimingProfile &timing = ntscTiming) {
        cartridge = std::make_unique<Cartridge>(nrom());
        ppu.attachCartridge(*cartridge);
        ppu.setTiming(timing);
        // Tile 1: left pixel only. Tile 2: solid colour 1. Tile 3: solid colour 3.
        for (uint16_t row = 0; row < 8; ++row) {
            poke(static_cast<uint16_t>(0x10 + row), 0x80);
            poke(static_cast<uint16_t>(0x20 + row), 0xff);
            poke(static_cast<uint16_t>(0x30 + row), 0xff);
            poke(static_cast<uint16_t>(0x38 + row), 0xff);
        }
        poke(0x3f00, 0x0f); // Backdrop.
        poke(0x3f01, 0x01); // Background palette 0.
        poke(0x3f11, 0x11); // Sprite palette 4.
        poke(0x3f13, 0x13);
        poke(0x3f15, 0x15); // Sprite palette 5.
    }
    void dot() { ppu.clockDot(*cartridge); }
    void runTo(int line, int d) {
        do dot(); while (ppu.scanline() != line || ppu.dot() != d);
    }
    void poke(uint16_t a, uint8_t value) {
        ppu.writeRegister(6, static_cast<uint8_t>(a >> 8));
        ppu.writeRegister(6, static_cast<uint8_t>(a));
        ppu.writeRegister(7, value);
    }
    void fillNametable(uint8_t tile) {
        ppu.writeRegister(6, 0x20);
        ppu.writeRegister(6, 0x00);
        for (int i = 0; i < 960; ++i) ppu.writeRegister(7, tile);
    }
    void sprite(uint8_t index, uint8_t y, uint8_t tile, uint8_t attributes, uint8_t x) {
        ppu.writeRegister(3, static_cast<uint8_t>(index * 4));
        for (uint8_t value : {y, tile, attributes, x}) ppu.writeRegister(4, value);
    }
    void hideAll() {
        for (uint8_t i = 0; i < 64; ++i) sprite(i, 0xff, 0, 0, 0);
    }
    void show(uint8_t mask, uint8_t control = 0) {
        ppu.writeRegister(0, control);
        ppu.writeRegister(5, 0);
        ppu.writeRegister(5, 0);
        ppu.writeRegister(1, mask);
        runTo(NesPpu::vblankLine, 2);
        runTo(NesPpu::vblankLine, 2); // Second picture: OAM and scroll fully applied.
    }
    uint8_t at(int x, int y) const { return ppu.completedIndex(x, y); }
};
// RAM $0200..02FF = 0..255, OAMADDR = 5, then OAM DMA from page 2.
const std::vector<uint8_t> dmaProgram = {
    0xa2, 0x00,             // LDX #0
    0x8a,                   // loop: TXA
    0x9d, 0x00, 0x02,       // STA $0200,X
    0xe8,                   // INX
    0xd0, 0xf9,             // BNE loop
    0xa9, 0x05, 0x8d, 0x03, 0x20, // OAMADDR = 5
    0xa9, 0x02, 0x8d, 0x14, 0x40, // STA $4014
    0x4c, 0x13, 0xc0,       // JMP $C013
};
struct DmaRun {
    uint64_t heldCycles = 0;
    uint64_t mapperDuring = 0;
    std::array<uint8_t, 256> oam{};
};
DmaRun runDma(unsigned shift) {
    Machine machine(nrom(dmaProgram));
    machine.stallCpuCycles(shift); // Shifts CPU cycle parity before the program.
    DmaRun run;
    for (unsigned i = 0; i < 20000 && machine.oamDmaTransfers() == 0; ++i) {
        const bool held = machine.oamDmaActive();
        const uint64_t mapper = machine.clocks().mapperCycles;
        machine.tickCpuCycle();
        if (held) {
            ++run.heldCycles;
            run.mapperDuring += machine.clocks().mapperCycles - mapper;
        }
    }
    run.oam = dynamic_cast<const NesPpu &>(machine.ppuClock()).oam();
    return run;
}
}

TEST_SUIT_BEGIN(PpuSprites)

TEST_CASE("A sprite at OAM Y appears from scanline Y+1 with its own palette") {
    Bench b;
    b.hideAll();
    b.sprite(0, 10, 2, 0x00, 20);
    b.show(0x1e);
    EXPECT_EQ(b.at(20, 10), 0x0f);
    EXPECT_EQ(b.at(20, 11), 0x11);
    EXPECT_EQ(b.at(27, 18), 0x11);
    EXPECT_EQ(b.at(28, 11), 0x0f);
    EXPECT_EQ(b.at(20, 19), 0x0f);
}

TEST_CASE("At most eight sprites per line in OAM order, with the overflow flag for a ninth") {
    Bench eight;
    eight.hideAll();
    for (uint8_t i = 0; i < 8; ++i) eight.sprite(i, 50, 2, 0, static_cast<uint8_t>(i * 16));
    eight.show(0x1e);
    EXPECT_EQ((eight.ppu.status() & 0x20), 0);
    EXPECT_EQ(eight.at(112, 51), 0x11);

    Bench nine;
    nine.hideAll();
    for (uint8_t i = 0; i < 9; ++i) nine.sprite(i, 50, 2, 0, static_cast<uint8_t>(i * 16));
    nine.ppu.writeRegister(0, 0);
    nine.ppu.writeRegister(1, 0x1e);
    nine.runTo(52, 0);
    EXPECT_EQ((nine.ppu.status() & 0x20), 0x20);
    nine.runTo(NesPpu::vblankLine, 2);
    EXPECT_EQ(nine.at(112, 51), 0x11);
    EXPECT_EQ(nine.at(128, 51), 0x0f); // The ninth sprite is not drawn.
}

TEST_CASE("Sprite limit off draws every sprite on a line, yet $2002 overflow and sprite 0 hit stay as on hardware") {
    for (bool hardware : {true, false}) {
        Bench b;
        b.ppu.setSpriteLimit(hardware);
        b.fillNametable(2);
        b.hideAll();
        for (uint8_t i = 0; i < 12; ++i) b.sprite(i, 50, 2, 0, static_cast<uint8_t>(i * 16));
        b.ppu.writeRegister(0, 0);
        b.ppu.writeRegister(1, 0x1e);
        b.runTo(52, 0);
        EXPECT_EQ((b.ppu.status() & 0x20), 0x20); // Overflow, as on hardware, in both modes.
        b.runTo(NesPpu::vblankLine, 2);
        EXPECT_EQ(b.at(112, 51), 0x11);           // Eighth sprite.
        EXPECT_EQ(b.at(128, 51), (hardware ? 0x01 : 0x11)); // Ninth: background with the limit, sprite without.
        EXPECT_EQ(b.at(176, 51), (hardware ? 0x01 : 0x11)); // Twelfth.
        EXPECT_EQ((b.ppu.status() & 0x40), 0x40); // Sprite 0 hit unchanged.
        EXPECT_EQ(b.ppu.spriteZeroHitDot().value(), 51u * 341u + 1u);
    }
}

TEST_CASE("Lower OAM index wins even when it is behind the background") {
    Bench b;
    b.fillNametable(2); // Opaque background everywhere.
    b.hideAll();
    b.sprite(0, 30, 2, 0x20, 40); // Behind background.
    b.sprite(1, 30, 2, 0x01, 40); // In front, palette 5, but lower priority in OAM.
    b.sprite(2, 30, 2, 0x01, 60); // Alone in front.
    b.show(0x1e);
    EXPECT_EQ(b.at(40, 31), 0x01); // Background shows through sprite 0's "behind" pixel.
    EXPECT_EQ(b.at(60, 31), 0x15);
}

TEST_CASE("Horizontal and vertical flip, 8x16 sprites and sprite left clipping") {
    Bench b;
    b.hideAll();
    b.sprite(0, 20, 1, 0x40, 100); // Tile 1 (left column) flipped: rightmost column.
    b.sprite(1, 40, 1, 0x00, 0);   // At x = 0: clipped when PPUMASK bit 2 is clear.
    b.show(0x1e);
    EXPECT_EQ(b.at(100, 21), 0x0f);
    EXPECT_EQ(b.at(107, 21), 0x11);
    EXPECT_EQ(b.at(0, 41), 0x11);
    b.show(0x1a); // Sprite left column hidden.
    EXPECT_EQ(b.at(0, 41), 0x0f);

    Bench tall;
    tall.hideAll();
    tall.sprite(0, 60, 0x02, 0x00, 30); // 8x16 from $0000: tiles 2 (top) and 3 (bottom).
    tall.sprite(1, 60, 0x02, 0x80, 50); // Vertically flipped: tile 3 on top.
    tall.show(0x1e, 0x20);
    EXPECT_EQ(tall.at(30, 61), 0x11);  // Tile 2: colour 1.
    EXPECT_EQ(tall.at(30, 69), 0x13);  // Tile 3: colour 3.
    EXPECT_EQ(tall.at(50, 61), 0x13);
    EXPECT_EQ(tall.at(50, 69), 0x11);
    EXPECT_EQ(tall.at(30, 77), 0x0f);
}

TEST_CASE("Sprite 0 hit needs opaque pixels on both layers, never x=255, at a known dot") {
    Bench b;
    b.fillNametable(2);
    b.hideAll();
    b.sprite(0, 50, 2, 0x00, 40);
    b.show(0x1e);
    EXPECT_EQ((b.ppu.status() & 0x40), 0x40);
    EXPECT_EQ(b.ppu.spriteZeroHitDot().value(), 51u * 341u + 41u); // First pixel x=40 on line 51.

    Bench transparent;
    transparent.fillNametable(2);
    transparent.hideAll();
    transparent.sprite(0, 50, 0, 0x00, 40); // Tile 0: fully transparent.
    transparent.sprite(1, 50, 2, 0x00, 40); // Opaque, but not sprite 0.
    transparent.show(0x1e);
    EXPECT_EQ((transparent.ppu.status() & 0x40), 0);

    Bench edge;
    edge.fillNametable(2);
    edge.hideAll();
    edge.sprite(0, 50, 1, 0x00, 255); // Only pixel at x = 255.
    edge.show(0x1e);
    EXPECT_EQ((edge.ppu.status() & 0x40), 0);

    Bench noBackground;
    noBackground.hideAll();
    noBackground.sprite(0, 50, 2, 0x00, 40);
    noBackground.show(0x1e);
    EXPECT_EQ((noBackground.ppu.status() & 0x40), 0);
}

TEST_CASE("OAMDATA writes during rendering and in the PAL refresh window are lost") {
    Bench ntsc;
    ntsc.runTo(250, 0);                 // NTSC vblank: free access.
    ntsc.ppu.writeRegister(3, 0x00);
    ntsc.ppu.writeRegister(4, 0x11);
    EXPECT_EQ(ntsc.ppu.oam()[0], 0x11);
    ntsc.ppu.writeRegister(1, 0x18);
    ntsc.runTo(100, 100);               // Rendering.
    ntsc.ppu.writeRegister(3, 0x00);
    ntsc.ppu.writeRegister(4, 0x22);
    EXPECT_EQ(ntsc.ppu.oam()[0], 0x11);
    EXPECT_EQ(ntsc.ppu.oamAddress(), 0x04);

    Bench pal(palTiming);
    pal.runTo(260, 0);                  // Early PAL vblank (241..264): free access.
    pal.ppu.writeRegister(3, 0x00);
    pal.ppu.writeRegister(4, 0x33);
    EXPECT_EQ(pal.ppu.oam()[0], 0x33);
    pal.runTo(270, 0);                  // Forced OAM refresh, rendering off.
    pal.ppu.writeRegister(3, 0x01);
    pal.ppu.writeRegister(4, 0x44);
    EXPECT_EQ(pal.ppu.oam()[1], 0x00);
    pal.runTo(311, 0);                  // Pre-render line: free again with rendering off.
    pal.ppu.writeRegister(3, 0x01);
    pal.ppu.writeRegister(4, 0x55);
    EXPECT_EQ(pal.ppu.oam()[1], 0x55);
}

TEST_CASE("OAM DMA copies 256 bytes from OAMADDR with wrap in 513 or 514 cycles by parity") {
    const DmaRun even = runDma(0);
    const DmaRun odd = runDma(1);
    EXPECT_TRUE((std::set<uint64_t>{even.heldCycles, odd.heldCycles} == std::set<uint64_t>{513, 514}));
    EXPECT_EQ(even.mapperDuring, even.heldCycles); // Mapper (and APU/PPU) keep running.
    for (unsigned i = 0; i < 256; ++i) {
        EXPECT_EQ(even.oam[(5u + i) & 0xffu], static_cast<uint8_t>(i));
        EXPECT_EQ(odd.oam[(5u + i) & 0xffu], static_cast<uint8_t>(i));
    }
}

TEST_SUIT_END
