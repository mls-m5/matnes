#include "mls-unit-test/unittest.h"
#include "nrom.h"

#include <sstream>
#include <stdexcept>

TEST_SUIT_BEGIN(Nrom)

TEST_CASE("Bundled example boots from reset and stores $42 in RAM") {
    const auto rom = matnes::cartrige::loadRom(MATNES_EXAMPLE_ROM);
    EXPECT_EQ(rom.header.mapper(), 0u);
    EXPECT_EQ(rom.progRomData.size(), matnes::cartrige::romUnits);

    matnes::NromMachine machine(rom);
    EXPECT_EQ(machine.cpu().PC(), 0xc123);
    EXPECT_EQ(static_cast<unsigned>(machine.cpu().peek(0x8123).value()), 0xa9u);
    for (int i = 0; i < 5; ++i) {
        machine.tick();
    }
    EXPECT_EQ(static_cast<unsigned>(machine.cpu().peek(0x10).value()), 0x42u);
    EXPECT_EQ(machine.cpu().PC(), 0xc127);
}

TEST_CASE("32 KiB ROM maps two distinct PRG banks") {
    matnes::cartrige::RomData rom;
    rom.progRomData.resize(2 * matnes::cartrige::romUnits);
    rom.progRomData[0] = 0x01;
    rom.progRomData[0x4000] = 0x02;
    matnes::NromMachine machine(rom);
    EXPECT_EQ(static_cast<unsigned>(machine.cpu().peek(0x8000).value()), 1u);
    EXPECT_EQ(static_cast<unsigned>(machine.cpu().peek(0xc000).value()), 2u);
}

TEST_CASE("Reject truncated payload and unsupported mapper") {
    matnes::cartrige::RomData rom;
    rom.progRomData.resize(matnes::cartrige::romUnits);
    rom.header.flags6 = 0x50;
    rom.header.flags7 = 0x40; // Mapper 69
    std::ostringstream bytes;
    EXPECT_TRUE(matnes::cartrige::saveRom(rom, bytes));
    std::istringstream input(bytes.str());
    auto parsed = matnes::cartrige::loadRom(input);
    EXPECT_EQ(parsed.header.mapper(), 69u);
    auto unsupported = parsed;
    unsupported.header.flags6 = 0x50; // Mapper 5 (MMC5) is not implemented.
    unsupported.header.flags7 = 0;
    EXPECT_THROW(matnes::NromMachine{unsupported}, std::runtime_error);

    std::istringstream truncated(bytes.str().substr(0, 17));
    EXPECT_THROW(matnes::cartrige::loadRom(truncated), std::runtime_error);
}

TEST_SUIT_END
