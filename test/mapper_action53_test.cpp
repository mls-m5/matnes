#include "cartridge.h"
#include "mapper_action53.h"
#include "mls-unit-test/unittest.h"
#include "state_io.h"

#include <array>

namespace {
using namespace matnes;

// Synthetic Action 53 board: 16 KiB PRG banks filled with their own number,
// CHR-RAM. No game data.
cartrige::RomData action53Rom(std::size_t prgBanks) {
    cartrige::RomData rom;
    rom.header.flags6 = 0xc0; // Mapper 28: low nibble 12 ...
    rom.header.flags7 = 0x10; // ... high nibble 1.
    rom.header.romSize = static_cast<uint8_t>(prgBanks);
    for (std::size_t bank = 0; bank < prgBanks; ++bank) rom.progRomData.append(16 * 1024, static_cast<char>(bank));
    return rom;
}

void reg(Action53Mapper &mapper, uint8_t index, uint8_t value) {
    mapper.write(0x5000, index); // $00, $01, $80 or $81.
    mapper.write(0x8000, value);
}

std::array<uint8_t, 4> pages(const IMapper &mapper) {
    std::array<uint8_t, 4> p{};
    for (unsigned i = 0; i < 4; ++i) p[i] = mapper.ciramPage(static_cast<uint16_t>(0x2000 + i * 0x400));
    return p;
}
} // namespace

TEST_SUIT_BEGIN(MapperAction53)

TEST_CASE("Action 53 powers on with the last 32 KiB and selects registers through $5000") {
    const auto rom = action53Rom(32); // 512 KiB.
    Action53Mapper mapper(rom);
    EXPECT_EQ(mapper.peek(0x8000).value(), 30);
    EXPECT_EQ(mapper.peek(0xffff).value(), 31);
    EXPECT_TRUE(mapper.write(0x5000, 0x81));
    EXPECT_EQ(mapper.registers()[3], 0xff);
    mapper.write(0x8000, 0x02); // Outer bank 2 (32 KiB units), 32 KiB mode, size 32 KiB.
    EXPECT_EQ(mapper.peek(0x8000).value(), 4);
    EXPECT_EQ(mapper.peek(0xc000).value(), 5);
    EXPECT_TRUE(!mapper.write(0x6000, 1)); // No work RAM.
    EXPECT_TRUE(!mapper.peek(0x6000));
}

TEST_CASE("Action 53 game sizes take inner bank bits from the inner register") {
    const auto rom = action53Rom(32);
    Action53Mapper mapper(rom);
    reg(mapper, 0x81, 0x04);       // Outer 4: 16 KiB banks 8-9 ...
    reg(mapper, 0x80, 0x10);       // ... 32 KiB mode, game size 64 KiB.
    reg(mapper, 0x01, 0x01);       // Inner 1: the second 32 KiB of the 64 KiB game.
    EXPECT_EQ(mapper.peek(0x8000).value(), 10);
    EXPECT_EQ(mapper.peek(0xc000).value(), 11);
    reg(mapper, 0x01, 0x03);       // Inner bit 1 is above the 64 KiB game: from outer.
    EXPECT_EQ(mapper.peek(0x8000).value(), 10);
    reg(mapper, 0x80, 0x30);       // Game size 256 KiB: inner bits 0-3.
    EXPECT_EQ(mapper.peek(0x8000).value(), 6); // (8 & ~15) | (3 << 1): all inner.
}

TEST_CASE("Action 53 UNROM modes fix the game's first or last bank") {
    const auto rom = action53Rom(32);
    Action53Mapper mapper(rom);
    reg(mapper, 0x81, 0x07);       // Outer 7: banks 14-15 are the game's last 32 KiB.
    reg(mapper, 0x80, 0x2e);       // UNROM ($C000 fixed), game size 128 KiB, vertical.
    reg(mapper, 0x01, 0x02);
    EXPECT_EQ(mapper.peek(0x8000).value(), 10); // (14 & ~7) | 2.
    EXPECT_EQ(mapper.peek(0xc000).value(), 15); // Fixed: outer << 1 | 1.
    reg(mapper, 0x80, 0x2a);       // $8000 fixed, $C000 switched.
    EXPECT_EQ(mapper.peek(0x8000).value(), 14);
    EXPECT_EQ(mapper.peek(0xc000).value(), 10);
}

TEST_CASE("Action 53 mirroring, one-screen page from bit 4 and CHR-RAM banks") {
    const auto rom = action53Rom(4);
    Action53Mapper mapper(rom);
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{0, 0, 0, 0}));
    reg(mapper, 0x80, 0x02);
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{0, 1, 0, 1}));
    reg(mapper, 0x80, 0x03);
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{0, 0, 1, 1}));
    reg(mapper, 0x80, 0x00);
    reg(mapper, 0x01, 0x10);       // AOROM-style write: bit 4 picks page 1.
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{1, 1, 1, 1}));
    reg(mapper, 0x00, 0x02);       // CHR bank 2 of the 32 KiB CHR-RAM; bit 4 clear: page 0.
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{0, 0, 0, 0}));
    EXPECT_TRUE(mapper.ppuWrite(0x0123, 0x5a));
    reg(mapper, 0x00, 0x03);
    EXPECT_EQ(mapper.ppuPeek(0x0123).value(), 0);
    reg(mapper, 0x00, 0x02);
    EXPECT_EQ(mapper.ppuPeek(0x0123).value(), 0x5a);
    EXPECT_EQ(mapper.chrWindow(0x0000)[0x123], 0x5a);
}

TEST_CASE("Action 53 savestates restore registers, select and CHR-RAM") {
    const auto rom = action53Rom(16);
    Action53Mapper mapper(rom);
    reg(mapper, 0x81, 0x03);
    reg(mapper, 0x00, 0x01);
    mapper.ppuWrite(0x0010, 0x77);
    mapper.write(0x5000, 0x80);
    StateWriter out;
    mapper.saveState(out);
    Action53Mapper copy(rom);
    StateReader in(out.data());
    copy.loadState(in);
    EXPECT_TRUE(copy.registers() == mapper.registers());
    EXPECT_EQ(copy.peek(0x8000).value(), mapper.peek(0x8000).value());
    EXPECT_EQ(copy.ppuPeek(0x0010).value(), 0x77);
    copy.write(0x8000, 0x03); // The restored select is $80: horizontal.
    EXPECT_TRUE(pages(copy) == (std::array<uint8_t, 4>{0, 0, 1, 1}));
}

TEST_CASE("Cartridge loads mapper 28 from the header") {
    Cartridge cartridge(action53Rom(8));
    EXPECT_EQ(cartridge.peek(0xfffe).value(), 7);
}

TEST_SUIT_END
