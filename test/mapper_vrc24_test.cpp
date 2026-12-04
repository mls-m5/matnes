#include "cartridge.h"
#include "mapper_vrc24.h"
#include "mls-unit-test/unittest.h"

namespace {
using namespace matnes;

cartrige::RomData vrcRom(unsigned mapper, std::size_t prgBanks8 = 16, std::size_t chrBanks1 = 128) {
    cartrige::RomData rom;
    rom.header.flags6 = static_cast<uint8_t>((mapper & 0x0fu) << 4);
    rom.header.flags7 = static_cast<uint8_t>(mapper & 0xf0u);
    rom.header.romSize = static_cast<uint8_t>(prgBanks8 / 2);
    rom.header.chRomSize = static_cast<uint8_t>(chrBanks1 / 8);
    for (std::size_t b = 0; b < prgBanks8; ++b) rom.progRomData.append(8 * 1024, static_cast<char>(b));
    for (std::size_t b = 0; b < chrBanks1; ++b) rom.charRomData.append(1024, static_cast<char>(b));
    return rom;
}

// Writes register `reg` (0-3) of the $X000 block using the mapper's wiring.
uint16_t regAddress(unsigned mapper, uint16_t base, unsigned reg) {
    const unsigned lo = reg & 1u, hi = (reg >> 1) & 1u;
    switch (mapper) {
    case 21: return static_cast<uint16_t>(base | (lo << 1) | (hi << 2));
    case 22: return static_cast<uint16_t>(base | (lo << 1) | hi);
    case 23: return static_cast<uint16_t>(base | lo | (hi << 1));
    default: return static_cast<uint16_t>(base | (lo << 1) | hi); // 25
    }
}
} // namespace

TEST_SUIT_BEGIN(MapperVrc24)

TEST_CASE("Register select follows each mapper number's wiring, both variants at once") {
    const auto r21 = vrcRom(21), r23 = vrcRom(23), r25 = vrcRom(25), r22 = vrcRom(22);
    Vrc24Mapper m21(r21), m23(r23), m25(r25), m22(r22);
    EXPECT_EQ(m21.registerSelect(0xb002), 1u); // VRC4a A1.
    EXPECT_EQ(m21.registerSelect(0xb040), 1u); // VRC4c A6.
    EXPECT_EQ(m21.registerSelect(0xb084), 2u); // A2 / A7.
    EXPECT_EQ(m23.registerSelect(0xb001), 1u); // VRC4f/VRC2b A0.
    EXPECT_EQ(m23.registerSelect(0xb004), 1u); // VRC4e A2.
    EXPECT_EQ(m23.registerSelect(0xb00a), 2u); // A1 / A3.
    EXPECT_EQ(m25.registerSelect(0xb002), 1u); // VRC4b A1.
    EXPECT_EQ(m25.registerSelect(0xb001), 2u); // A0.
    EXPECT_EQ(m22.registerSelect(0xb001), 2u); // VRC2a: A0 is the high select.
}

TEST_CASE("PRG: two switchable banks, second-last and last fixed, VRC4 swap mode") {
    for (const unsigned mapper : {21u, 23u, 25u}) {
        const auto rom = vrcRom(mapper);
        Vrc24Mapper m(rom);
        m.write(0x8000, 3);
        m.write(0xa000, 5);
        EXPECT_EQ(m.peek(0x8000).value(), 3);
        EXPECT_EQ(m.peek(0xa000).value(), 5);
        EXPECT_EQ(m.peek(0xc000).value(), 14);
        EXPECT_EQ(m.peek(0xe000).value(), 15);
        m.write(regAddress(mapper, 0x9000, 2), 0x02);
        EXPECT_EQ(m.peek(0x8000).value(), 14);
        EXPECT_EQ(m.peek(0xc000).value(), 3);
    }
}

TEST_CASE("CHR: 1 KiB banks from nibble pairs; VRC2a drops the low bit; mirroring modes") {
    const auto rom = vrcRom(23);
    Vrc24Mapper m(rom);
    m.write(regAddress(23, 0xc000, 2), 0x0a); // Slot 3 low nibble.
    m.write(regAddress(23, 0xc000, 3), 0x04); // Slot 3 high bits: bank $4A.
    EXPECT_EQ(m.ppuPeek(0x0c00).value(), 0x4a);
    EXPECT_EQ(m.chrWindow(0x0c00)[0], 0x4a);
    const auto rom22 = vrcRom(22);
    Vrc24Mapper m22(rom22);
    m22.write(regAddress(22, 0xb000, 0), 0x06);
    EXPECT_EQ(m22.ppuPeek(0x0000).value(), 3);
    m.write(0x9000, 1);
    EXPECT_EQ(m.ciramPage(0x2800), 1);
    m.write(0x9000, 3);
    EXPECT_EQ(m.ciramPage(0x2000), 1);
}

TEST_CASE("VRC4 IRQ: cycle mode counts CPU cycles up to FF, scanline mode every 341/3 cycles; ack restores E") {
    const auto rom = vrcRom(21);
    Vrc24Mapper m(rom);
    m.write(regAddress(21, 0xf000, 0), 0x0c);
    m.write(regAddress(21, 0xf000, 1), 0x0f); // Latch $FC.
    m.write(regAddress(21, 0xf000, 2), 0x07); // E, enable, cycle mode.
    EXPECT_EQ(m.irqCounter(), 0xfc);
    for (int i = 0; i < 3; ++i) m.clockCpu();
    EXPECT_TRUE(!m.irqPending());
    m.clockCpu(); // FF -> reload and IRQ.
    EXPECT_TRUE(m.irqPending());
    EXPECT_EQ(m.irqCounter(), 0xfc);
    m.write(regAddress(21, 0xf000, 3), 0); // Ack: enable = E (1).
    EXPECT_TRUE(!m.irqPending());
    m.write(regAddress(21, 0xf000, 0), 0x0e); // Latch $FE.
    m.write(regAddress(21, 0xf000, 2), 0x02); // Scanline mode, E = 0.
    int cycles = 0;
    while (!m.irqPending() && cycles < 1000) {
        m.clockCpu();
        ++cycles;
    }
    EXPECT_TRUE(cycles >= 2 * 113 && cycles <= 2 * 114 + 1); // Two scanlines.
    m.write(regAddress(21, 0xf000, 3), 0); // Ack with E = 0: stays disabled.
    for (int i = 0; i < 1000; ++i) m.clockCpu();
    EXPECT_TRUE(!m.irqPending());
}

TEST_CASE("Savestates round-trip; mappers 21, 22, 23 and 25 load from the header") {
    const auto rom = vrcRom(25);
    Vrc24Mapper m(rom);
    m.write(0x8000, 7);
    m.write(0x6000, 0x12);
    m.write(regAddress(25, 0xe000, 3), 0x1f);
    StateWriter saved;
    m.saveState(saved);
    Vrc24Mapper other(rom);
    StateReader reader(saved.data());
    other.loadState(reader);
    EXPECT_TRUE(other.describeState() == m.describeState());
    EXPECT_EQ(other.peek(0x6000).value(), 0x12);
    for (const unsigned mapper : {21u, 22u, 23u, 25u}) {
        EXPECT_TRUE(Cartridge(vrcRom(mapper)).profile()->type == BoardType::Vrc24);
    }
}

TEST_SUIT_END
