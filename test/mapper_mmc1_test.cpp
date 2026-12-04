#include "assembler.h"
#include "machine.h"
#include "mapper_mmc1.h"
#include "mls-unit-test/unittest.h"

#include <array>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace {
using namespace matnes;

// Synthetic board: every 16 KiB PRG bank and every 4 KiB CHR bank is filled
// with its own bank number. No game data. chrBanks 0 means 8 KiB CHR-RAM.
cartrige::RomData mmc1Rom(std::size_t prgBanks, std::size_t chrBanks) {
    cartrige::RomData rom;
    rom.header.flags6 = 0x10; // Mapper 1, iNES 1.0.
    rom.header.romSize = static_cast<uint8_t>(prgBanks);
    rom.header.chRomSize = static_cast<uint8_t>(chrBanks / 2);
    for (std::size_t bank = 0; bank < prgBanks; ++bank) rom.progRomData.append(Mmc1Mapper::prgBankSize, static_cast<char>(bank));
    for (std::size_t bank = 0; bank < chrBanks; ++bank) rom.charRomData.append(Mmc1Mapper::chrBankSize, static_cast<char>(bank));
    return rom;
}

// Five serial writes, one CPU cycle apart and two clocks between them so
// that none counts as a consecutive-cycle write.
void serial(Mmc1Mapper &mapper, uint16_t address, uint8_t value) {
    for (unsigned bit = 0; bit < 5; ++bit) {
        mapper.write(address, static_cast<uint8_t>((value >> bit) & 1u));
        mapper.clockCpu();
        mapper.clockCpu();
    }
}

uint8_t prgByte(const Mmc1Mapper &mapper, uint16_t address) { return mapper.peek(address).value(); }
uint8_t chr(const Mmc1Mapper &mapper, uint16_t address) { return mapper.ppuPeek(address).value(); }
} // namespace

TEST_SUIT_BEGIN(MapperMmc1)

TEST_CASE("Power-on PRG mode 3: bank 0 at 8000 and the last bank fixed at C000") {
    const auto rom = mmc1Rom(8, 4);
    Mmc1Mapper mapper(rom);
    EXPECT_EQ(prgByte(mapper, 0x8000), 0);
    EXPECT_EQ(prgByte(mapper, 0xbfff), 0);
    EXPECT_EQ(prgByte(mapper, 0xc000), 7);
    EXPECT_EQ(prgByte(mapper, 0xffff), 7);
}

TEST_CASE("Five serial writes load the register chosen by the last write's address") {
    const auto rom = mmc1Rom(8, 4);
    Mmc1Mapper mapper(rom);
    serial(mapper, 0xe000, 5);
    EXPECT_EQ(mapper.prgBank(), 5);
    EXPECT_EQ(prgByte(mapper, 0x8000), 5);
    EXPECT_EQ(prgByte(mapper, 0xc000), 7);
    // The first four writes may go anywhere: only the fifth address counts.
    for (unsigned bit = 0; bit < 4; ++bit) {
        mapper.write(0x8000, 1);
        mapper.clockCpu();
        mapper.clockCpu();
    }
    EXPECT_EQ(mapper.prgBank(), 5); // Nothing stored yet.
    mapper.write(0xe000, 0);
    EXPECT_EQ(mapper.prgBank(), 0x0f);
    EXPECT_EQ(prgByte(mapper, 0x8000), 7); // 15 mod 8 banks.
}

TEST_CASE("Bit 7 clears the shift register and sets PRG mode 3") {
    const auto rom = mmc1Rom(8, 4);
    Mmc1Mapper mapper(rom);
    serial(mapper, 0x8000, 0x08); // Control: PRG mode 2 (first bank fixed).
    serial(mapper, 0xe000, 3);
    EXPECT_EQ(prgByte(mapper, 0x8000), 0);
    EXPECT_EQ(prgByte(mapper, 0xc000), 3);
    mapper.write(0xe000, 1); // Two bits of a new value ...
    mapper.clockCpu();
    mapper.clockCpu();
    mapper.write(0xe000, 1);
    mapper.clockCpu();
    mapper.clockCpu();
    mapper.write(0x8000, 0x80); // ... thrown away.
    mapper.clockCpu();
    mapper.clockCpu();
    EXPECT_EQ((mapper.control() & 0x0c), 0x0c);
    EXPECT_EQ(prgByte(mapper, 0x8000), 3);
    EXPECT_EQ(prgByte(mapper, 0xc000), 7);
    serial(mapper, 0xe000, 2); // A full value afterwards starts from bit 0.
    EXPECT_EQ(mapper.prgBank(), 2);
}

TEST_CASE("Of writes on consecutive CPU cycles only the first counts") {
    const auto rom = mmc1Rom(8, 4);
    Mmc1Mapper mapper(rom);
    mapper.write(0xe000, 1);
    mapper.clockCpu();
    mapper.write(0xe000, 1); // Next cycle: ignored (read-modify-write double write).
    mapper.clockCpu();
    mapper.clockCpu();
    for (unsigned bit = 0; bit < 4; ++bit) {
        mapper.write(0xe000, 0);
        mapper.clockCpu();
        mapper.clockCpu();
    }
    EXPECT_EQ(mapper.prgBank(), 1); // 1,0,0,0,0: the ignored 1 never shifted in.
    // A bit-7 reset on the cycle after a write is ignored too.
    mapper.write(0xe000, 1);
    mapper.clockCpu();
    mapper.write(0xe000, 0x80);
    mapper.clockCpu();
    mapper.clockCpu();
    for (unsigned bit = 0; bit < 4; ++bit) {
        mapper.write(0xe000, 0);
        mapper.clockCpu();
        mapper.clockCpu();
    }
    EXPECT_EQ(mapper.prgBank(), 1);
}

TEST_CASE("PRG modes: 32 KiB ignores the low bit, mode 2 fixes the first bank") {
    const auto rom = mmc1Rom(8, 4);
    Mmc1Mapper mapper(rom);
    serial(mapper, 0x8000, 0x00); // Mode 0: 32 KiB.
    serial(mapper, 0xe000, 5);
    EXPECT_EQ(prgByte(mapper, 0x8000), 4);
    EXPECT_EQ(prgByte(mapper, 0xc000), 5);
    serial(mapper, 0x8000, 0x04); // Mode 1 is also 32 KiB.
    EXPECT_EQ(prgByte(mapper, 0x8000), 4);
    serial(mapper, 0x8000, 0x08); // Mode 2.
    EXPECT_EQ(prgByte(mapper, 0x8000), 0);
    EXPECT_EQ(prgByte(mapper, 0xc000), 5);
    serial(mapper, 0x8000, 0x0c); // Mode 3.
    EXPECT_EQ(prgByte(mapper, 0x8000), 5);
    EXPECT_EQ(prgByte(mapper, 0xc000), 7);
}

TEST_CASE("CHR: one 8 KiB bank ignores bit 0, two 4 KiB banks are independent") {
    const auto rom = mmc1Rom(2, 16);
    Mmc1Mapper mapper(rom);
    serial(mapper, 0xa000, 5); // 8 KiB mode (control bit 4 clear): banks 4 and 5.
    serial(mapper, 0xc000, 9); // Ignored in 8 KiB mode.
    EXPECT_EQ(chr(mapper, 0x0000), 4);
    EXPECT_EQ(chr(mapper, 0x1fff), 5);
    serial(mapper, 0x8000, 0x1c); // 4 KiB mode.
    EXPECT_EQ(chr(mapper, 0x0000), 5);
    EXPECT_EQ(chr(mapper, 0x0fff), 5);
    EXPECT_EQ(chr(mapper, 0x1000), 9);
    EXPECT_EQ(mapper.chrWindow(0x1400)[0], 9);
    serial(mapper, 0xc000, 0x13); // Reduced modulo 16 banks.
    EXPECT_EQ(chr(mapper, 0x1000), 3);
    EXPECT_TRUE(mapper.ppuWrite(0x0000, 0xaa)); // CHR-ROM: ignored.
    EXPECT_EQ(chr(mapper, 0x0000), 5);
}

TEST_CASE("Control bits 0-1 select one-screen, vertical or horizontal CIRAM") {
    const auto rom = mmc1Rom(2, 2);
    Mmc1Mapper mapper(rom);
    const auto pages = [&mapper] {
        std::array<uint8_t, 4> p{};
        for (unsigned i = 0; i < 4; ++i) p[i] = mapper.ciramPage(static_cast<uint16_t>(0x2000 + i * 0x400));
        return p;
    };
    serial(mapper, 0x8000, 0x0c);
    EXPECT_TRUE(pages() == (std::array<uint8_t, 4>{0, 0, 0, 0}));
    serial(mapper, 0x8000, 0x0d);
    EXPECT_TRUE(pages() == (std::array<uint8_t, 4>{1, 1, 1, 1}));
    serial(mapper, 0x8000, 0x0e);
    EXPECT_TRUE(pages() == (std::array<uint8_t, 4>{0, 1, 0, 1}));
    serial(mapper, 0x8000, 0x0f);
    EXPECT_TRUE(pages() == (std::array<uint8_t, 4>{0, 0, 1, 1}));
}

TEST_CASE("Work RAM: PRG bank bit 4 disables it, and on SNROM-style boards CHR bank 0 bit 4") {
    const auto rom = mmc1Rom(8, 0); // 128 KiB PRG, CHR-RAM: SNROM-style.
    Mmc1Mapper mapper(rom);
    EXPECT_TRUE(mapper.write(0x6000, 0x42));
    EXPECT_EQ(prgByte(mapper, 0x6000), 0x42);
    serial(mapper, 0xe000, 0x10);
    EXPECT_TRUE(!mapper.peek(0x6000)); // Open bus.
    mapper.write(0x6000, 0x99);
    serial(mapper, 0xe000, 0x00);
    EXPECT_EQ(prgByte(mapper, 0x6000), 0x42); // The disabled write did not land.
    serial(mapper, 0xa000, 0x10);
    EXPECT_TRUE(!mapper.ramEnabled());
    serial(mapper, 0xa000, 0x00);
    EXPECT_TRUE(mapper.ramEnabled());
    Mmc1Mapper noRam(rom, 0);
    EXPECT_TRUE(!noRam.peek(0x6000));
}

TEST_CASE("SUROM: CHR bank 0 bit 4 selects the 256 KiB PRG half, fixed bank included") {
    const auto rom = mmc1Rom(32, 0);
    Mmc1Mapper mapper(rom);
    EXPECT_EQ(prgByte(mapper, 0xc000), 15);
    serial(mapper, 0xa000, 0x10);
    serial(mapper, 0xe000, 2);
    EXPECT_EQ(prgByte(mapper, 0x8000), 18);
    EXPECT_EQ(prgByte(mapper, 0xc000), 31);
    EXPECT_TRUE(mapper.ramEnabled()); // Bit 4 is the PRG half here, not a RAM disable.
}

TEST_CASE("CHR-RAM is writable through the selected 4 KiB banks") {
    const auto rom = mmc1Rom(2, 0);
    Mmc1Mapper mapper(rom);
    serial(mapper, 0x8000, 0x1c); // 4 KiB mode.
    serial(mapper, 0xa000, 1);
    serial(mapper, 0xc000, 0);
    EXPECT_TRUE(mapper.ppuWrite(0x0010, 0x5a)); // Bank 1, offset $10.
    EXPECT_EQ(chr(mapper, 0x1010), 0);
    serial(mapper, 0xc000, 1);
    EXPECT_EQ(chr(mapper, 0x1010), 0x5a);
}

TEST_CASE("Savestate round trip restores registers, the shift register and RAM; bad values are refused") {
    const auto rom = mmc1Rom(8, 0);
    Mmc1Mapper mapper(rom);
    serial(mapper, 0x8000, 0x1e);
    serial(mapper, 0xe000, 6);
    mapper.write(0x6123, 0x77);
    mapper.ppuWrite(0x0042, 0x33);
    mapper.write(0xe000, 1); // A pending bit in the shift register.
    StateWriter saved;
    mapper.saveState(saved);
    Mmc1Mapper other(rom);
    StateReader reader(saved.data());
    other.loadState(reader);
    EXPECT_TRUE(other.describeState() == mapper.describeState());
    EXPECT_EQ(prgByte(other, 0x8000), 6);
    EXPECT_EQ(prgByte(other, 0x6123), 0x77);
    EXPECT_EQ(chr(other, 0x0042), 0x33);
    other.clockCpu();
    other.clockCpu();
    mapper.clockCpu();
    mapper.clockCpu();
    for (unsigned bit = 0; bit < 4; ++bit) {
        other.write(0xe000, 0);
        mapper.write(0xe000, 0);
        other.clockCpu();
        other.clockCpu();
        mapper.clockCpu();
        mapper.clockCpu();
    }
    EXPECT_EQ(other.prgBank(), 1);
    EXPECT_EQ(mapper.prgBank(), 1);
    std::string bad = saved.data();
    bad[4 + 8192 + 4 + 8192 + 1] = 5; // Shift count 5 is impossible.
    StateReader badReader(bad);
    EXPECT_THROW(other.loadState(badReader), StateError);
    EXPECT_EQ(other.prgBank(), 1); // Unchanged after the refused load.
}

TEST_CASE("Mapper 1 loads from the header without a board choice; Mega Man 2 dumps are known") {
    Cartridge cartridge(mmc1Rom(16, 0));
    EXPECT_TRUE(cartridge.profile()->type == BoardType::Mmc1);
    EXPECT_TRUE(cartridge.profile()->region == Region::Ntsc);
    EXPECT_EQ(cartridge.profile()->prgRamSize, 8u * 1024);
    EXPECT_EQ(cartridge.peek(0xfffc).value(), 15);
    const auto europe = knownBoardProfile(0xa6638cbau);
    EXPECT_TRUE(europe && europe->type == BoardType::Mmc1 && europe->region == Region::Pal);
    const auto usa = knownBoardProfile(0x0fcfc04du);
    EXPECT_TRUE(usa && usa->region == Region::Ntsc);
}

TEST_CASE("Integration: INC on ROM is a read-modify-write, so only its first write reaches the shift register") {
    // $E000 reads $00, so INC writes $00 (dummy) and then $01 on the next
    // cycle: MMC1 keeps the 0 and drops the 1. Then 1,0,0,0 complete the
    // value %00010 = 2. Without the rule the bits would be 0,1,1,0,0 = 6.
    const char *source = R"(
.org $C000
reset:
    INC $E000
    LDA #1
    STA $E000
    LDA #0
    STA $E000
    STA $E000
    STA $E000
    LDA $8000
    STA $10
loop:
    JMP loop
.org $FFFA
.word reset, reset, reset
)";
    auto rom = mmc1Rom(8, 0);
    std::istringstream stream(source);
    const auto image = assembleProgram(stream);
    for (const auto &[address, value] : image.bytes) {
        rom.progRomData[7 * Mmc1Mapper::prgBankSize + (address - 0xc000)] = static_cast<char>(value);
    }
    rom.progRomData[7 * Mmc1Mapper::prgBankSize + 0x2000] = 0; // $E000 reads $00.
    Machine machine(std::make_unique<Cartridge>(std::move(rom)), std::make_unique<PpuClockCounter>(),
                    std::make_unique<ApuClockCounter>());
    for (int i = 0; i < 200; ++i) machine.tickCpuCycle();
    EXPECT_EQ(static_cast<int>(machine.peek(0x10).value()), 2);
}

TEST_SUIT_END
