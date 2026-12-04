#include "cartridge.h"
#include "mapper_mmc2.h"
#include "mls-unit-test/unittest.h"

namespace {
using namespace matnes;

// PRG in 8 KiB banks and CHR in 4 KiB banks, each filled with its number.
cartrige::RomData mmc2Rom(unsigned mapper, std::size_t prgBanks8, std::size_t chrBanks4) {
    cartrige::RomData rom;
    rom.header.flags6 = static_cast<uint8_t>((mapper & 0x0fu) << 4);
    rom.header.romSize = static_cast<uint8_t>(prgBanks8 / 2);
    rom.header.chRomSize = static_cast<uint8_t>(chrBanks4 / 2);
    for (std::size_t b = 0; b < prgBanks8; ++b) rom.progRomData.append(8 * 1024, static_cast<char>(b));
    for (std::size_t b = 0; b < chrBanks4; ++b) rom.charRomData.append(4 * 1024, static_cast<char>(0x40 + b));
    return rom;
}
} // namespace

TEST_SUIT_BEGIN(MapperMmc2)

TEST_CASE("MMC2 PRG: 8 KiB at 8000, the last three banks fixed") {
    const auto rom = mmc2Rom(9, 16, 32);
    Mmc2Mapper mapper(rom, false, 0);
    mapper.write(0xa000, 5);
    EXPECT_EQ(mapper.peek(0x8000).value(), 5);
    EXPECT_EQ(mapper.peek(0xa000).value(), 13);
    EXPECT_EQ(mapper.peek(0xc000).value(), 14);
    EXPECT_EQ(mapper.peek(0xe000).value(), 15);
    EXPECT_TRUE(!mapper.peek(0x6000)); // No work RAM on MMC2.
}

TEST_CASE("MMC2 CHR latches: reading 0FD8 / 0FE8 and 1FD8-1FDF / 1FE8-1FEF switch the bank after the read") {
    const auto rom = mmc2Rom(9, 16, 32);
    Mmc2Mapper mapper(rom, false, 0);
    mapper.write(0xb000, 1); // $0000 when $FD.
    mapper.write(0xc000, 2); // $0000 when $FE (power-on latch).
    mapper.write(0xd000, 3); // $1000 when $FD.
    mapper.write(0xe000, 4); // $1000 when $FE.
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), 0x42);
    EXPECT_EQ(mapper.ppuPeek(0x1000).value(), 0x44);
    EXPECT_EQ(mapper.ppuRead(0x0fd8).value(), 0x42); // The read itself still sees the old bank.
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), 0x41);
    mapper.ppuRead(0x0fd9); // MMC2: only exactly $0FD8 / $0FE8 on the left.
    mapper.ppuRead(0x0fe9);
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), 0x41);
    mapper.ppuRead(0x0fe8);
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), 0x42);
    mapper.ppuRead(0x1fdb); // Right half: the whole range.
    EXPECT_EQ(mapper.ppuPeek(0x1000).value(), 0x43);
    mapper.ppuPeek(0x1fe8); // A peek never moves a latch.
    EXPECT_EQ(mapper.ppuPeek(0x1000).value(), 0x43);
    mapper.ppuRead(0x1fef);
    EXPECT_EQ(mapper.ppuPeek(0x1000).value(), 0x44);
    mapper.write(0xf000, 1);
    EXPECT_EQ(mapper.ciramPage(0x2800), 1); // Horizontal.
}

TEST_CASE("MMC4: 16 KiB PRG with the last fixed, work RAM, left latch on whole ranges; savestates") {
    const auto rom = mmc2Rom(10, 16, 32);
    Mmc2Mapper mapper(rom, true, 8 * 1024);
    mapper.write(0xa000, 3);
    EXPECT_EQ(mapper.peek(0x8000).value(), 6);
    EXPECT_EQ(mapper.peek(0xbfff).value(), 7);
    EXPECT_EQ(mapper.peek(0xc000).value(), 14);
    mapper.write(0x6000, 0x77);
    EXPECT_EQ(mapper.peek(0x6000).value(), 0x77);
    mapper.write(0xb000, 9);
    mapper.ppuRead(0x0fdc);
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), 0x49);
    StateWriter saved;
    mapper.saveState(saved);
    Mmc2Mapper other(rom, true, 8 * 1024);
    StateReader reader(saved.data());
    other.loadState(reader);
    EXPECT_TRUE(other.describeState() == mapper.describeState());
    EXPECT_EQ(other.peek(0x6000).value(), 0x77);
    EXPECT_TRUE(Cartridge(mmc2Rom(10, 16, 32)).profile()->type == BoardType::Mmc4);
    EXPECT_TRUE(Cartridge(mmc2Rom(9, 16, 32)).profile()->type == BoardType::Mmc2);
}

TEST_SUIT_END
