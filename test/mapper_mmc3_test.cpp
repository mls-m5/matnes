#include "apu2a03.h"
#include "assembler.h"
#include "machine.h"
#include "mapper_mmc3.h"
#include "nes_ppu.h"
#include "mls-unit-test/unittest.h"

#include <array>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
using namespace matnes;

// Synthetic TxROM: every 8 KiB PRG bank and every 1 KiB CHR bank is filled
// with its own bank number. No game data.
cartrige::RomData mmc3Rom(std::size_t prgBanks, std::size_t chrBanks) {
    cartrige::RomData rom;
    rom.header.flags6 = 0x40; // Mapper 4, horizontal mirroring.
    rom.header.romSize = static_cast<uint8_t>(prgBanks / 2);
    rom.header.chRomSize = static_cast<uint8_t>(chrBanks / 8);
    for (std::size_t bank = 0; bank < prgBanks; ++bank) rom.progRomData.append(Mmc3Mapper::prgBankSize, static_cast<char>(bank));
    for (std::size_t bank = 0; bank < chrBanks; ++bank) rom.charRomData.append(Mmc3Mapper::chrBankSize, static_cast<char>(bank));
    return rom;
}

std::array<uint8_t, 4> prgBanks(const Mmc3Mapper &mapper) {
    std::array<uint8_t, 4> b{};
    for (unsigned i = 0; i < 4; ++i) b[i] = mapper.peek(static_cast<uint16_t>(0x8000 + i * 0x2000)).value();
    return b;
}
std::array<uint8_t, 8> chrBanks(const Mmc3Mapper &mapper) {
    std::array<uint8_t, 8> b{};
    for (unsigned i = 0; i < 8; ++i) b[i] = mapper.ppuPeek(static_cast<uint16_t>(i * 0x400)).value();
    return b;
}

// One A12 rise after `low` CPU cycles low.
void a12Rise(Mmc3Mapper &mapper, unsigned low) {
    mapper.ppuAddress(0x0000);
    for (unsigned i = 0; i < low; ++i) mapper.clockCpu();
    mapper.ppuAddress(0x1000);
}
} // namespace

TEST_SUIT_BEGIN(MapperMmc3)

TEST_CASE("PRG: R6/R7 at 8000/A000, the second-last and last banks fixed; mode 1 swaps 8000 and C000") {
    const auto rom = mmc3Rom(16, 64);
    Mmc3Mapper mapper(rom);
    EXPECT_TRUE(prgBanks(mapper) == (std::array<uint8_t, 4>{0, 1, 14, 15}));
    mapper.write(0x8000, 6);
    mapper.write(0x8001, 3);
    mapper.write(0x8000, 7);
    mapper.write(0x8001, 20); // Modulo 16.
    EXPECT_TRUE(prgBanks(mapper) == (std::array<uint8_t, 4>{3, 4, 14, 15}));
    mapper.write(0x8000, 0x40);
    EXPECT_TRUE(prgBanks(mapper) == (std::array<uint8_t, 4>{14, 4, 3, 15}));
    mapper.write(0x9ffe, 0x06); // Every even address in $8000-$9FFF selects.
    EXPECT_TRUE(prgBanks(mapper) == (std::array<uint8_t, 4>{3, 4, 14, 15}));
}

TEST_CASE("CHR: two 2 KiB and four 1 KiB banks, swapped by inversion") {
    const auto rom = mmc3Rom(4, 64);
    Mmc3Mapper mapper(rom);
    const std::array<uint8_t, 6> values{9, 20, 30, 31, 32, 33};
    for (unsigned r = 0; r < 6; ++r) {
        mapper.write(0x8000, static_cast<uint8_t>(r));
        mapper.write(0x8001, values[r]);
    }
    EXPECT_TRUE(chrBanks(mapper) == (std::array<uint8_t, 8>{8, 9, 20, 21, 30, 31, 32, 33}));
    mapper.write(0x8000, 0x80);
    EXPECT_TRUE(chrBanks(mapper) == (std::array<uint8_t, 8>{30, 31, 32, 33, 8, 9, 20, 21}));
    EXPECT_EQ(mapper.chrWindow(0x1400)[0], 9);
}

TEST_CASE("Mirroring from A000, work RAM at 6000, and mapper 4 loads from the header") {
    const auto rom = mmc3Rom(4, 8);
    Mmc3Mapper mapper(rom);
    EXPECT_EQ(mapper.ciramPage(0x2400), 0); // Header: horizontal.
    EXPECT_EQ(mapper.ciramPage(0x2800), 1);
    mapper.write(0xa000, 0);
    EXPECT_EQ(mapper.ciramPage(0x2400), 1); // Vertical.
    mapper.write(0xa000, 1);
    EXPECT_EQ(mapper.ciramPage(0x2400), 0);
    EXPECT_TRUE(mapper.write(0x7fff, 0x5a));
    EXPECT_EQ(mapper.peek(0x7fff).value(), 0x5a);
    const Cartridge cartridge(mmc3Rom(4, 8));
    EXPECT_TRUE(cartridge.profile()->type == BoardType::Mmc3);
    EXPECT_TRUE(cartridge.watchesPpuAddress());
}

TEST_CASE("IRQ counter: reload on 0 or C001, decrement otherwise, IRQ when it reaches 0") {
    const auto rom = mmc3Rom(4, 8);
    Mmc3Mapper mapper(rom);
    mapper.write(0xc000, 2); // Latch.
    mapper.write(0xc001, 0); // Reload on the next clock.
    mapper.write(0xe001, 0); // Enable.
    a12Rise(mapper, 3);
    EXPECT_EQ(mapper.irqCounter(), 2);
    a12Rise(mapper, 3);
    EXPECT_EQ(mapper.irqCounter(), 1);
    EXPECT_TRUE(!mapper.irqPending());
    a12Rise(mapper, 3);
    EXPECT_EQ(mapper.irqCounter(), 0);
    EXPECT_TRUE(mapper.irqPending());
    mapper.write(0xe000, 0); // Disable and acknowledge.
    EXPECT_TRUE(!mapper.irqPending());
    a12Rise(mapper, 3); // 0: reload to 2, no IRQ (disabled anyway).
    EXPECT_EQ(mapper.irqCounter(), 2);
    // Latch 0 with IRQs on: every clock reloads 0 and raises the IRQ.
    mapper.write(0xc000, 0);
    mapper.write(0xc001, 0);
    mapper.write(0xe001, 0);
    a12Rise(mapper, 3);
    EXPECT_TRUE(mapper.irqPending());
}

TEST_CASE("A12 filter: a rise after fewer than three low CPU cycles does not clock") {
    const auto rom = mmc3Rom(4, 8);
    Mmc3Mapper mapper(rom);
    mapper.write(0xc000, 5);
    mapper.write(0xc001, 0);
    a12Rise(mapper, 3);
    EXPECT_EQ(mapper.irqCounter(), 5);
    a12Rise(mapper, 2);
    EXPECT_EQ(mapper.irqCounter(), 5);
    mapper.ppuAddress(0x1fff); // Staying high is no new rise.
    EXPECT_EQ(mapper.irqCounter(), 5);
    a12Rise(mapper, 10);
    EXPECT_EQ(mapper.irqCounter(), 4);
}

TEST_CASE("Savestate round trip restores banks and the IRQ state") {
    const auto rom = mmc3Rom(8, 16);
    Mmc3Mapper mapper(rom);
    mapper.write(0x8000, 0xc6);
    mapper.write(0x8001, 5);
    mapper.write(0xc000, 7);
    mapper.write(0xc001, 0);
    mapper.write(0xe001, 0);
    a12Rise(mapper, 4);
    mapper.ppuAddress(0x0000);
    mapper.clockCpu();
    StateWriter saved;
    mapper.saveState(saved);
    Mmc3Mapper other(rom);
    StateReader reader(saved.data());
    other.loadState(reader);
    EXPECT_TRUE(other.describeState() == mapper.describeState());
    mapper.clockCpu();
    mapper.clockCpu();
    mapper.ppuAddress(0x1000);
    other.clockCpu();
    other.clockCpu();
    other.ppuAddress(0x1000);
    EXPECT_EQ(other.irqCounter(), 6);
    EXPECT_EQ(mapper.irqCounter(), 6);
}

TEST_CASE("Integration: with BG at 0000 and sprites at 1000 the counter clocks once per line, an IRQ every 11 with latch 10") {
    // Wait two vblanks, set latch 10, enable IRQs and rendering. The handler
    // acknowledges and re-enables. Sprite patterns (empty slots included)
    // are fetched from $1000 on dots 257-320 of every rendered line.
    const char *source = R"(
.org $E000
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #$40
    STA $4017
wait1:
    BIT $2002
    BPL wait1
wait2:
    BIT $2002
    BPL wait2
    LDA #10
    STA $C000
    STA $C001
    STA $E001
    LDA #$08
    STA $2000
    LDA #$18
    STA $2001
    CLI
loop:
    JMP loop
irq:
    STA $E000
    STA $E001
    RTI
.org $FFFA
.word reset, reset, irq
)";
    auto rom = mmc3Rom(4, 8);
    std::istringstream stream(source);
    const auto image = assembleProgram(stream);
    for (const auto &[address, value] : image.bytes) {
        rom.progRomData[3 * Mmc3Mapper::prgBankSize + (address - 0xe000)] = static_cast<char>(value);
    }
    auto ppuOwned = std::make_unique<NesPpu>();
    NesPpu *ppu = ppuOwned.get();
    Machine machine(std::make_unique<Cartridge>(std::move(rom)), std::move(ppuOwned),
                    std::make_unique<Apu2A03>(Region::Ntsc));
    std::vector<int> lines;
    bool before = false;
    const uint64_t startFrame = ppu->frameNumber();
    while (ppu->frameNumber() < startFrame + 6) {
        machine.tickCpuCycle();
        const bool now = machine.cartridge().irqPending();
        if (now && !before && ppu->frameNumber() == startFrame + 5) lines.push_back(ppu->scanline());
        before = now;
    }
    // One clock per rendered line (visible and pre-render): with latch 10
    // the IRQ rises every 11th line. The counter runs on across frames, so
    // only the spacing is fixed: 21 or 22 rises within lines 0-239.
    ASSERT_TRUE(lines.size() >= 21);
    for (std::size_t i = 1; i < lines.size(); ++i) EXPECT_EQ(lines[i] - lines[i - 1], 11);
    EXPECT_TRUE(lines.front() < 11);
}

TEST_SUIT_END
