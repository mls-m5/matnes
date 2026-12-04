#include "cartridge.h"
#include "mls-unit-test/unittest.h"

#include <type_traits>
#include <utility>

namespace {
using namespace matnes;
static_assert(nromCiramPage(0x2000, false) == 0 && nromCiramPage(0x2400, false) == 0);
static_assert(nromCiramPage(0x2800, false) == 1 && nromCiramPage(0x2c00, false) == 1);
static_assert(nromCiramPage(0x2000, true) == 0 && nromCiramPage(0x2400, true) == 1);
static_assert(nromCiramPage(0x2800, true) == 0 && nromCiramPage(0x2c00, true) == 1);
static_assert(!std::is_move_constructible_v<Cartridge>);
cartrige::RomData testRom(std::size_t banks = 1) {
    cartrige::RomData rom;
    rom.progRomData.assign(banks * cartrige::romUnits, 0);
    return rom;
}
}

TEST_SUIT_BEGIN(Cartridge)

TEST_CASE("Cartridge retains PRG CHR metadata and maps NROM16 without copying banks") {
    auto rom = testRom();
    rom.header.flags6 = 1;
    rom.progRomData[0] = 0x42;
    rom.progRomData[0x3fff] = 0x55;
    rom.charRomData.assign(8192, 0);
    rom.charRomData[0] = 0x11;
    rom.charRomData[8191] = 0x22;
    matnes::Cartridge cartridge(std::move(rom));
    EXPECT_EQ(cartridge.rom().progRomData.size(), 16384u);
    EXPECT_EQ(cartridge.rom().charRomData.size(), 8192u);
    EXPECT_EQ(cartridge.rom().header.flags6, 1);
    EXPECT_EQ(cartridge.peek(0x8000).value(), 0x42);
    EXPECT_EQ(cartridge.peek(0xc000).value(), 0x42);
    EXPECT_EQ(cartridge.peek(0xbfff).value(), 0x55);
    EXPECT_EQ(cartridge.peek(0xffff).value(), 0x55);
    EXPECT_TRUE(cartridge.write(0x8000, 0x99));
    EXPECT_EQ(cartridge.peek(0xc000).value(), 0x42);
    EXPECT_EQ(cartridge.ppuRead(0).value(), 0x11);
    EXPECT_EQ(cartridge.ppuRead(0x1fff).value(), 0x22);
    EXPECT_TRUE(cartridge.ppuWrite(0, 0x77));
    EXPECT_EQ(cartridge.ppuPeek(0).value(), 0x11); // CHR-ROM stays read-only.
    EXPECT_EQ(static_cast<uint8_t>(cartridge.rom().charRomData[0]), 0x11);
}

TEST_CASE("NROM32 has distinct PRG banks and vectors accessible before clocking") {
    auto rom = testRom(2);
    rom.progRomData[0] = 1;
    rom.progRomData[0x4000] = 2;
    rom.progRomData[0x7ffc] = 0x23;
    rom.progRomData[0x7ffd] = static_cast<char>(0xc1);
    matnes::Cartridge cartridge(std::move(rom));
    EXPECT_EQ(cartridge.read(0x8000).value(), 1);
    EXPECT_EQ(cartridge.read(0xc000).value(), 2);
    EXPECT_EQ(cartridge.read(0xfffc).value(), 0x23);
    EXPECT_EQ(cartridge.read(0xfffd).value(), 0xc1);
    EXPECT_TRUE(!cartridge.irqPending());
}

TEST_CASE("CHR RAM is separate writable 8KiB and PRG RAM preserves both endpoints") {
    matnes::Cartridge cartridge(testRom());
    EXPECT_TRUE(cartridge.rom().charRomData.empty());
    EXPECT_EQ(cartridge.ppuPeek(0).value(), 0);
    EXPECT_EQ(cartridge.ppuPeek(0x1fff).value(), 0);
    EXPECT_TRUE(cartridge.ppuWrite(0, 0x42));
    EXPECT_TRUE(cartridge.ppuWrite(0x1fff, 0x77));
    EXPECT_EQ(cartridge.ppuRead(0).value(), 0x42);
    EXPECT_EQ(cartridge.ppuRead(0x1fff).value(), 0x77);
    EXPECT_TRUE(cartridge.rom().charRomData.empty());
    EXPECT_TRUE(!cartridge.ppuRead(0x2000));
    EXPECT_TRUE(!cartridge.ppuWrite(0x2000, 0x99));
    EXPECT_TRUE(cartridge.write(0x6000, 0x11));
    EXPECT_TRUE(cartridge.write(0x7fff, 0x22));
    EXPECT_EQ(cartridge.peek(0x6000).value(), 0x11);
    EXPECT_EQ(cartridge.peek(0x7fff).value(), 0x22);
    EXPECT_TRUE(!cartridge.read(0x4000));
    EXPECT_TRUE(!cartridge.write(0x4000, 0));
}

TEST_CASE("Actual mapper mirroring is wired to the same constexpr CIRAM rule") {
    for (const uint8_t flag : {uint8_t{0}, uint8_t{1}}) {
        auto rom = testRom();
        rom.header.flags6 = flag;
        matnes::Cartridge cartridge(std::move(rom));
        for (const uint16_t address : {uint16_t{0x2000}, uint16_t{0x2400}, uint16_t{0x2800}, uint16_t{0x2c00}}) {
            EXPECT_EQ(cartridge.ciramPage(address), nromCiramPage(address, flag != 0));
            EXPECT_EQ(cartridge.ciramPage(static_cast<uint16_t>(address + 0x1000)), nromCiramPage(address, flag != 0));
        }
    }
}

TEST_CASE("Normal factory refuses unimplemented mappers and malformed unsupported NROM boards") {
    auto mapper6 = testRom(); // Mapper 6: not implemented.
    mapper6.header.flags6 = 0x60;
    EXPECT_THROW(matnes::Cartridge{mapper6}, std::runtime_error);
    auto badPrg = testRom();
    badPrg.progRomData.resize(123);
    EXPECT_THROW(matnes::Cartridge{badPrg}, std::runtime_error);
    auto badChr = testRom();
    badChr.charRomData.resize(123);
    EXPECT_THROW(matnes::Cartridge{badChr}, std::runtime_error);
    auto trainer = testRom();
    trainer.trainerData.resize(512);
    EXPECT_THROW(matnes::Cartridge{trainer}, std::runtime_error);
    auto fourScreen = testRom();
    fourScreen.header.flags6 = 0x08;
    EXPECT_THROW(matnes::Cartridge{fourScreen}, std::runtime_error);
}

TEST_CASE("NROM-368 maps 48 KiB PRG from $4800 and has no RAM at $6000") {
    auto rom = testRom(3);
    for (std::size_t i = 0; i < rom.progRomData.size(); ++i) rom.progRomData[i] = static_cast<char>(i >> 11); // 2 KiB tags.
    matnes::Cartridge cartridge{rom};
    EXPECT_TRUE(!cartridge.peek(0x47ff));               // $4000-$47FF stays unmapped.
    EXPECT_EQ(cartridge.peek(0x4800).value(), 1);       // File offset $0800.
    EXPECT_EQ(cartridge.peek(0x6000).value(), 4);       // ROM, not RAM ...
    cartridge.write(0x6000, 0x99);
    EXPECT_EQ(cartridge.peek(0x6000).value(), 4);       // ... so writes change nothing.
    EXPECT_EQ(cartridge.peek(0x8000).value(), 8);
    EXPECT_EQ(cartridge.peek(0xffff).value(), 23);
    EXPECT_EQ(cartridge.prgWindow(0xe000)[0x1fff], 23);
    EXPECT_TRUE(cartridge.describeMapper().find("NROM-368") != std::string::npos);
}

TEST_SUIT_END
