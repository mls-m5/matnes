#include "cartridge.h"
#include "mapper_mmc5.h"
#include "mls-unit-test/unittest.h"

#include <array>

namespace {
using namespace matnes;

// 8 KiB PRG banks and 1 KiB CHR banks, each filled with its own number.
cartrige::RomData mmc5Rom(std::size_t prgBanks8 = 16, std::size_t chrBanks1 = 256) {
    cartrige::RomData rom;
    rom.header.flags6 = 0x50; // Mapper 5.
    rom.header.romSize = static_cast<uint8_t>(prgBanks8 / 2);
    rom.header.chRomSize = static_cast<uint8_t>(chrBanks1 / 8);
    for (std::size_t b = 0; b < prgBanks8; ++b) rom.progRomData.append(8 * 1024, static_cast<char>(b));
    for (std::size_t b = 0; b < chrBanks1; ++b) rom.charRomData.append(1024, static_cast<char>(b));
    return rom;
}

std::array<uint8_t, 4> windows(const Mmc5Mapper &m) {
    std::array<uint8_t, 4> w{};
    for (unsigned i = 0; i < 4; ++i) w[i] = m.peek(static_cast<uint16_t>(0x8000 + i * 0x2000)).value_or(0xee);
    return w;
}

// One rendered scanline as MMC5 sees it: pattern fetches, then the same
// nametable address three times (dummy fetches 337/339 and the next line's
// first fetch).
void scanline(Mmc5Mapper &m, uint16_t nametable) {
    m.ppuAddress(0x0123);
    m.ppuAddress(nametable);
    m.ppuAddress(nametable);
    m.ppuAddress(nametable);
    m.ppuAddress(0x0456);
}
} // namespace

TEST_SUIT_BEGIN(MapperMmc5)

TEST_CASE("PRG modes 0-3 and the always-ROM last register (power-on: mode 3, $5117 = FF)") {
    const auto rom = mmc5Rom();
    Mmc5Mapper m(rom);
    EXPECT_EQ(m.peek(0xe000).value(), 15);
    m.write(0x5114, 0x83);
    m.write(0x5115, 0x85);
    m.write(0x5116, 0x87);
    m.write(0x5117, 0x89);
    EXPECT_TRUE(windows(m) == (std::array<uint8_t, 4>{3, 5, 7, 9}));
    m.write(0x5100, 2); // 16 KiB ($5115, low bit ignored) + 8 KiB + 8 KiB.
    EXPECT_TRUE(windows(m) == (std::array<uint8_t, 4>{4, 5, 7, 9}));
    m.write(0x5100, 1); // 16 KiB + 16 KiB.
    EXPECT_TRUE(windows(m) == (std::array<uint8_t, 4>{4, 5, 8, 9}));
    m.write(0x5100, 0); // 32 KiB from $5117.
    EXPECT_TRUE(windows(m) == (std::array<uint8_t, 4>{8, 9, 10, 11}));
}

TEST_CASE("Work RAM: banks at 6000 and in the PRG windows, writable only after the protect codes") {
    const auto rom = mmc5Rom();
    Mmc5Mapper m(rom, 32 * 1024);
    m.write(0x6000, 0x11);
    EXPECT_EQ(m.peek(0x6000).value(), 0);
    m.write(0x5102, 2);
    m.write(0x5103, 1);
    m.write(0x5113, 1);
    m.write(0x6000, 0x11);
    m.write(0x5114, 0x01); // RAM bank 1 at $8000 (bit 7 clear).
    EXPECT_EQ(m.peek(0x8000).value(), 0x11);
    m.write(0x8001, 0x22);
    EXPECT_EQ(m.peek(0x6001).value(), 0x22);
    EXPECT_EQ(m.workRam().size(), 32u * 1024);
}

TEST_CASE("CHR: 1 KiB A set; with 8x16 sprites the background uses B and sprites A while rendering") {
    const auto rom = mmc5Rom();
    Mmc5Mapper m(rom);
    for (unsigned i = 0; i < 8; ++i) m.write(static_cast<uint16_t>(0x5120 + i), static_cast<uint8_t>(10 + i));
    for (unsigned i = 0; i < 4; ++i) m.write(static_cast<uint16_t>(0x5128 + i), static_cast<uint8_t>(40 + i));
    EXPECT_EQ(m.ppuPeek(0x0400).value(), 11); // 8x8 sprites: A everywhere.
    m.ppuRegisterWrite(0, 0x20);              // 8x16 sprites.
    m.ppuRegisterWrite(1, 0x18);              // Rendering on.
    scanline(m, 0x2000);                      // In frame.
    EXPECT_TRUE(m.inFrame());
    EXPECT_EQ(m.ppuPeek(0x1400).value(), 41); // Background: B set, mirrored into both halves.
    m.ppuSpriteFetch(true);
    EXPECT_EQ(m.ppuPeek(0x1400).value(), 15);
    m.ppuSpriteFetch(false);
    m.write(0x5130, 1); // Upper bits apply to the next register write.
    m.write(0x5120, 2);
    m.ppuSpriteFetch(true);
    EXPECT_EQ(m.ppuPeek(0x0000).value(), static_cast<uint8_t>((0x102 % 256)));
}

TEST_CASE("Nametables: CIRAM pages, ExRAM and fill mode from $5105") {
    const auto rom = mmc5Rom();
    Mmc5Mapper m(rom);
    m.write(0x5105, 0xe4); // NT0 page 0, NT1 page 1, NT2 ExRAM, NT3 fill.
    EXPECT_EQ(m.ciramPage(0x2000), 0);
    EXPECT_EQ(m.ciramPage(0x2400), 1);
    EXPECT_TRUE(!m.nametableRead(0x2000));
    m.write(0x5106, 0x33);
    m.write(0x5107, 2);
    EXPECT_EQ(m.nametableRead(0x2c10).value(), 0x33);
    EXPECT_EQ(m.nametableRead(0x2fc0).value(), 0xaa);
    EXPECT_TRUE(m.nametableWrite(0x2805, 0x77)); // PPU write into ExRAM (mode 0).
    EXPECT_EQ(m.nametableRead(0x2805).value(), 0x77);
    m.write(0x5c05, 0x99); // CPU write outside rendering in mode 0: stores 0.
    EXPECT_EQ(m.nametableRead(0x2805).value(), 0);
    m.write(0x5104, 2); // Mode 2: plain RAM, readable.
    m.write(0x5c05, 0x99);
    EXPECT_EQ(m.peek(0x5c05).value(), 0x99);
}

TEST_CASE("Multiplier and the scanline IRQ: compare, status, ack and frame end") {
    const auto rom = mmc5Rom();
    Mmc5Mapper m(rom);
    m.write(0x5205, 200);
    m.write(0x5206, 100);
    EXPECT_EQ(m.peek(0x5205).value(), ((200 * 100) & 0xff));
    EXPECT_EQ(m.peek(0x5206).value(), ((200 * 100) >> 8));
    m.write(0x5203, 3);
    m.write(0x5204, 0x80);
    scanline(m, 0x2000); // Line 0: in frame.
    EXPECT_EQ(m.peek(0x5204).value(), 0x40);
    scanline(m, 0x2040);
    scanline(m, 0x2080);
    EXPECT_TRUE(!m.irqPending());
    scanline(m, 0x20c0); // Line 3.
    EXPECT_TRUE(m.irqPending());
    EXPECT_EQ(m.read(0x5204).value(), 0xc0);
    EXPECT_TRUE(!m.irqPending()); // Reading acknowledges.
    for (int i = 0; i < 3; ++i) m.clockCpu(); // No PPU reads: the frame has ended.
    EXPECT_TRUE(!m.inFrame());
}

TEST_CASE("Savestates round-trip; mapper 5 loads from the header with 64 KiB work RAM") {
    const auto rom = mmc5Rom();
    Mmc5Mapper m(rom);
    m.write(0x5100, 1);
    m.write(0x5115, 0x86);
    m.write(0x5105, 0x44);
    m.write(0x5203, 9);
    StateWriter saved;
    m.saveState(saved);
    Mmc5Mapper other(rom);
    StateReader reader(saved.data());
    other.loadState(reader);
    EXPECT_TRUE(other.describeState() == m.describeState());
    EXPECT_TRUE(windows(other) == windows(m));
    const Cartridge cartridge(mmc5Rom());
    EXPECT_TRUE(cartridge.profile()->type == BoardType::Mmc5);
    EXPECT_EQ(cartridge.profile()->prgRamSize, 64u * 1024);
}

TEST_SUIT_END
