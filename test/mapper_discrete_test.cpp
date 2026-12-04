#include "cartridge.h"
#include "mapper_discrete.h"
#include "mls-unit-test/unittest.h"

#include <array>
#include <string>

namespace {
using namespace matnes;
using Kind = DiscreteMapper::Kind;

// Synthetic boards: PRG banks of `prgBank` bytes and 8 KiB CHR banks, each
// filled with its own number. No game data.
cartrige::RomData discreteRom(unsigned mapper, std::size_t prgBytes, std::size_t prgBank, std::size_t chrBanks,
                              bool vertical = false) {
    cartrige::RomData rom;
    rom.header.flags6 = static_cast<uint8_t>(((mapper & 0x0fu) << 4) | (vertical ? 1u : 0u));
    rom.header.flags7 = static_cast<uint8_t>(mapper & 0xf0u);
    rom.header.romSize = static_cast<uint8_t>(prgBytes / (16 * 1024));
    rom.header.chRomSize = static_cast<uint8_t>(chrBanks);
    for (std::size_t bank = 0; bank < prgBytes / prgBank; ++bank) rom.progRomData.append(prgBank, static_cast<char>(bank));
    for (std::size_t bank = 0; bank < chrBanks; ++bank) rom.charRomData.append(8 * 1024, static_cast<char>(0x40 + bank));
    return rom;
}

std::array<uint8_t, 4> pages(const IMapper &mapper) {
    std::array<uint8_t, 4> p{};
    for (unsigned i = 0; i < 4; ++i) p[i] = mapper.ciramPage(static_cast<uint16_t>(0x2000 + i * 0x400));
    return p;
}
} // namespace

TEST_SUIT_BEGIN(MapperDiscrete)

TEST_CASE("UxROM switches 16 KiB at 8000 and keeps the last bank at C000") {
    const auto rom = discreteRom(2, 128 * 1024, 16 * 1024, 0, true);
    DiscreteMapper mapper(rom, Kind::Uxrom);
    EXPECT_EQ(mapper.peek(0x8000).value(), 0);
    EXPECT_EQ(mapper.peek(0xc000).value(), 7);
    EXPECT_TRUE(mapper.write(0x8000, 3));
    EXPECT_EQ(mapper.peek(0xbfff).value(), 3);
    EXPECT_EQ(mapper.peek(0xffff).value(), 7);
    mapper.write(0xffff, 9); // Anywhere in $8000-$FFFF; reduced modulo 8.
    EXPECT_EQ(mapper.peek(0x8000).value(), 1);
    EXPECT_TRUE(!mapper.write(0x6000, 1)); // No work RAM.
    EXPECT_TRUE(!mapper.peek(0x6000));
    EXPECT_TRUE(mapper.ppuWrite(0x1234, 0x5a)); // 8 KiB CHR-RAM.
    EXPECT_EQ(mapper.ppuPeek(0x1234).value(), 0x5a);
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{0, 1, 0, 1}));
}

TEST_CASE("CNROM switches 8 KiB CHR, mirrors 16 KiB PRG and uses header mirroring") {
    const auto rom = discreteRom(3, 16 * 1024, 16 * 1024, 4);
    DiscreteMapper mapper(rom, Kind::Cnrom);
    EXPECT_EQ(mapper.peek(0x8000).value(), 0);
    EXPECT_EQ(mapper.peek(0xc000).value(), 0);
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), 0x40);
    mapper.write(0x8000, 2);
    EXPECT_EQ(mapper.ppuPeek(0x1fff).value(), 0x42);
    EXPECT_EQ(mapper.chrWindow(0x1c00)[0], 0x42);
    mapper.write(0x8000, 7); // Modulo 4 banks.
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), 0x43);
    EXPECT_TRUE(mapper.ppuWrite(0x0000, 0)); // CHR-ROM: ignored.
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), 0x43);
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{0, 0, 1, 1}));
}

TEST_CASE("AxROM switches 32 KiB PRG and picks a one-screen CIRAM page with bit 4") {
    const auto rom = discreteRom(7, 128 * 1024, 32 * 1024, 0);
    DiscreteMapper mapper(rom, Kind::Axrom);
    EXPECT_EQ(mapper.peek(0x8000).value(), 0);
    EXPECT_EQ(mapper.peek(0xffff).value(), 0);
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{0, 0, 0, 0}));
    mapper.write(0x8000, 0x12);
    EXPECT_EQ(mapper.peek(0x8000).value(), 2);
    EXPECT_EQ(mapper.peek(0xffff).value(), 2);
    EXPECT_TRUE(pages(mapper) == (std::array<uint8_t, 4>{1, 1, 1, 1}));
}

TEST_CASE("Bus conflicts only with NES 2.0 submapper 2: the latch gets value AND ROM") {
    auto rom = discreteRom(2, 64 * 1024, 16 * 1024, 0);
    rom.progRomData[3 * 16 * 1024 + 0x10] = 0x01; // $C010 in the fixed bank holds 1.
    DiscreteMapper plain(rom, Kind::Uxrom);
    plain.write(0xc010, 3);
    EXPECT_EQ(plain.latch(), 3);
    rom.header.flags7 = 0x08;          // NES 2.0 ...
    rom.header.reserved[0] = 0x20;     // ... submapper 2.
    DiscreteMapper conflicts(rom, Kind::Uxrom);
    EXPECT_TRUE(conflicts.busConflicts());
    conflicts.write(0xc010, 3);
    EXPECT_EQ(conflicts.latch(), 1);
    EXPECT_EQ(conflicts.peek(0x8000).value(), 1);
}

TEST_CASE("Savestates restore the latch and CHR-RAM; mappers 2, 3 and 7 load from the header") {
    const auto rom = discreteRom(2, 128 * 1024, 16 * 1024, 0);
    DiscreteMapper mapper(rom, Kind::Uxrom);
    mapper.write(0x8000, 5);
    mapper.ppuWrite(0x0100, 0x77);
    StateWriter saved;
    mapper.saveState(saved);
    DiscreteMapper other(rom, Kind::Uxrom);
    StateReader reader(saved.data());
    other.loadState(reader);
    EXPECT_EQ(other.peek(0x8000).value(), 5);
    EXPECT_EQ(other.ppuPeek(0x0100).value(), 0x77);
    EXPECT_TRUE(other.describeState() == mapper.describeState());

    EXPECT_TRUE(Cartridge(discreteRom(2, 128 * 1024, 16 * 1024, 0)).profile()->type == BoardType::Uxrom);
    EXPECT_TRUE(Cartridge(discreteRom(3, 32 * 1024, 16 * 1024, 2)).profile()->type == BoardType::Cnrom);
    const Cartridge axrom(discreteRom(7, 64 * 1024, 32 * 1024, 0));
    EXPECT_TRUE(axrom.profile()->type == BoardType::Axrom);
    EXPECT_EQ(axrom.profile()->prgRamSize, 0u);
}

TEST_CASE("Malformed discrete images are refused") {
    EXPECT_THROW(DiscreteMapper(discreteRom(3, 16 * 1024, 16 * 1024, 0), Kind::Cnrom), std::runtime_error);
    EXPECT_THROW(DiscreteMapper(discreteRom(7, 16 * 1024, 16 * 1024, 0), Kind::Axrom), std::runtime_error);
    EXPECT_THROW(DiscreteMapper(discreteRom(2, 32 * 1024, 16 * 1024, 2), Kind::Uxrom), std::runtime_error);
}

TEST_SUIT_END
