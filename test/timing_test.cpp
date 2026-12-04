#include "diagnostics.h"
#include "machine.h"
#include "mls-unit-test/unittest.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace {
using namespace matnes;

constexpr uint64_t dotsFor(const TimingProfile &timing, unsigned cycles, uint32_t phase = 0) {
    uint64_t dots = 0;
    for (unsigned i = 0; i < cycles; ++i) dots += ppuDotsForCpuCycle(timing, phase);
    return dots;
}
constexpr uint32_t phaseAfter(const TimingProfile &timing, unsigned cycles) {
    uint32_t phase = 0;
    for (unsigned i = 0; i < cycles; ++i) ppuDotsForCpuCycle(timing, phase);
    return phase;
}
// The same integer accumulator the Machine uses.
static_assert(dotsFor(palTiming, 5) == 16);
static_assert(dotsFor(palTiming, 1000) == 3200);
static_assert(dotsFor(ntscTiming, 1000) == 3000);
static_assert(dotsFor(ntscTiming, 1) == 3 && phaseAfter(ntscTiming, 1) == 0);
static_assert(dotsFor(palTiming, 1) == 3 && dotsFor(palTiming, 4) == 12); // 3,3,3,3,4.
static_assert(phaseAfter(palTiming, 4) == 4 && phaseAfter(palTiming, 5) == 0);
// The remainder carries: splitting a run never changes the dot total.
static_assert(dotsFor(palTiming, 3) + dotsFor(palTiming, 4, phaseAfter(palTiming, 3)) == dotsFor(palTiming, 7));

// Regional clocks: NTSC master/12 CPU and master/4 PPU; PAL master/16 and master/5.
static_assert(ntscTiming.cpuDivider == 12 && ntscTiming.ppuDivider == 4);
static_assert(palTiming.cpuDivider == 16 && palTiming.ppuDivider == 5);
static_assert(ntscTiming.masterHzNumerator / (ntscTiming.masterHzDenominator * ntscTiming.cpuDivider) == 1'789'772);
static_assert(palTiming.masterHzNumerator / (palTiming.masterHzDenominator * palTiming.cpuDivider) == 1'662'607);
static_assert(palTiming.masterHzNumerator / (palTiming.masterHzDenominator * palTiming.ppuDivider) == 5'320'342);
static_assert(ntscTiming.scanlines == 262 && ntscTiming.oddFrameSkip);
static_assert(palTiming.scanlines == 312 && !palTiming.oddFrameSkip);
static_assert(ntscTiming.apuTables.noisePeriods[15] == 4068 && palTiming.apuTables.noisePeriods[15] == 3778);
static_assert(ntscTiming.apuTables.dmcRates[0] == 428 && palTiming.apuTables.dmcRates[0] == 398);
static_assert(&timingFor(Region::Pal) == &palTiming && &timingFor(Region::Ntsc) == &ntscTiming);
static_assert(cpuCyclesForMilliseconds(ntscTiming, 1000) == 1'789'773);
static_assert(cpuCyclesForMilliseconds(palTiming, 1000) == 1'662'608);

cartrige::RomData nromLoop() {
    cartrige::RomData rom;
    rom.progRomData.assign(cartrige::romUnits, 0);
    rom.progRomData[0] = 0x4c; // JMP $C000
    rom.progRomData[1] = 0x00;
    rom.progRomData[2] = static_cast<char>(0xc0);
    rom.progRomData[0x3ffc] = 0x00;
    rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
    return rom;
}

// FME-7 program in the fixed $E000 bank: counter = $0010, then D = $81.
cartrige::RomData fme7CounterProgram() {
    const std::vector<uint8_t> code = {
        0xa9, 0x0e, 0x8d, 0x00, 0x80, 0xa9, 0x10, 0x8d, 0x00, 0xa0, // E = $10
        0xa9, 0x0f, 0x8d, 0x00, 0x80, 0xa9, 0x00, 0x8d, 0x00, 0xa0, // F = $00
        0xa9, 0x0d, 0x8d, 0x00, 0x80, 0xa9, 0x81, 0x8d, 0x00, 0xa0, // D = $81
        0x4c, 0x1e, 0xe0,                                           // JMP $E01E
    };
    cartrige::RomData rom;
    rom.header.flags6 = 0x50;
    rom.header.flags7 = 0x40;
    rom.progRomData.assign(4 * 8192, 0);
    const std::size_t fixed = 3 * 8192;
    for (std::size_t i = 0; i < code.size(); ++i) rom.progRomData[fixed + i] = static_cast<char>(code[i]);
    rom.progRomData[fixed + 0x1ffc] = 0x00;
    rom.progRomData[fixed + 0x1ffd] = static_cast<char>(0xe0);
    rom.charRomData.assign(8192, 0);
    return rom;
}

class EnableWrite final : public IBusObserver {
public:
    explicit EnableWrite(const Machine *&machine) : _machine(machine) {}
    void onRead(uint16_t, uint8_t) override {}
    void onWrite(uint16_t address, uint8_t value) override {
        // Observer runs inside the CPU tick, before the machine counts it.
        if (address == 0xa000 && value == 0x81) cycle = _machine->clocks().cpuCycles + 1;
    }
    std::optional<uint64_t> cycle;
private:
    const Machine *&_machine;
};

// Cycles from the enabling D write (inclusive) until the mapper IRQ line rises.
uint64_t irqDelay(Region region) {
    const Machine *pointer = nullptr;
    EnableWrite observer(pointer);
    // Synthetic mapper 69 dumps are unknown boards: give an explicit FME-7 profile.
    Machine machine(std::make_unique<Cartridge>(fme7CounterProgram(), ExplicitProfile{BoardType::Fme7, region}),
                    std::make_unique<PpuClockCounter>(), std::make_unique<ApuClockCounter>());
    if (machine.timing().region != region) return 0;
    pointer = &machine;
    machine.observeBus(&observer);
    for (unsigned i = 0; i < 200; ++i) {
        machine.tickCpuCycle();
        if (machine.cartridge().irqPending()) {
            if (!observer.cycle) return 0;
            return machine.clocks().cpuCycles - *observer.cycle + 1;
        }
    }
    return 0;
}
}

TEST_SUIT_BEGIN(Timing)

TEST_CASE("PAL machine runs 16 dots per 5 CPU cycles and 3200 per 1000, through cold start") {
    Machine machine(nromLoop(), Region::Pal);
    EXPECT_TRUE(machine.timing().region == Region::Pal);
    EXPECT_EQ(machine.clocks().cpuCycles, 7u);
    EXPECT_EQ(machine.clocks().ppuDots, 22u); // floor(7 * 16 / 5)
    EXPECT_EQ(machine.ppuPhase(), 2u);
    const auto start = machine.clocks();
    for (int i = 0; i < 5; ++i) machine.tickCpuCycle();
    EXPECT_EQ(machine.clocks().ppuDots - start.ppuDots, 16u);
    for (int i = 0; i < 995; ++i) machine.tickCpuCycle();
    EXPECT_EQ(machine.clocks().ppuDots - start.ppuDots, 3200u);
    EXPECT_EQ(machine.clocks().cpuCycles - start.cpuCycles, 1000u);
    EXPECT_EQ(machine.clocks().mapperCycles - start.mapperCycles, 1000u);
    EXPECT_EQ(machine.clocks().apuCycles - start.apuCycles, 1000u);
    EXPECT_EQ(machine.ppuPhase(), 2u);
}

TEST_CASE("PAL phase remainder survives a CPU stall and NTSC stays exactly 3:1") {
    Machine pal(nromLoop(), Region::Pal);
    const auto palStart = pal.clocks();
    pal.tickCpuCycle();
    pal.stallCpuCycles(3);
    for (int i = 0; i < 3; ++i) pal.tickCpuCycle();
    pal.tickCpuCycle();
    EXPECT_EQ(pal.clocks().ppuDots - palStart.ppuDots, 16u);

    Machine ntsc(nromLoop());
    EXPECT_TRUE(ntsc.timing().region == Region::Ntsc);
    EXPECT_EQ(ntsc.clocks().ppuDots, 21u);
    const auto start = ntsc.clocks();
    ntsc.stallCpuCycles(500);
    for (int i = 0; i < 1000; ++i) ntsc.tickCpuCycle();
    EXPECT_EQ(ntsc.clocks().ppuDots - start.ppuDots, 3000u);
    EXPECT_EQ(ntsc.ppuPhase(), 0u);
}

TEST_CASE("Mapper IRQ after N CPU cycles stays N in both regions") {
    const uint64_t ntsc = irqDelay(Region::Ntsc);
    const uint64_t pal = irqDelay(Region::Pal);
    EXPECT_EQ(ntsc, 0x11u); // Counter $0010: 16 decrements, then the 0000 -> FFFF wrap.
    EXPECT_EQ(pal, ntsc);
}

TEST_CASE("Machine takes the board profile's region unless given one explicitly") {
    auto pal = std::make_unique<Cartridge>(nromLoop(), ExplicitProfile{BoardType::Nrom, Region::Pal});
    Machine fromProfile(std::move(pal), std::make_unique<PpuClockCounter>(), std::make_unique<ApuClockCounter>());
    EXPECT_TRUE(fromProfile.timing().region == Region::Pal);
    EXPECT_EQ(fromProfile.clocks().ppuDots, 22u);
    auto alsoPal = std::make_unique<Cartridge>(nromLoop(), ExplicitProfile{BoardType::Nrom, Region::Pal});
    Machine overridden(std::move(alsoPal), std::make_unique<PpuClockCounter>(), std::make_unique<ApuClockCounter>(),
                       nullptr, Region::Ntsc);
    EXPECT_TRUE(overridden.timing().region == Region::Ntsc);
    Machine header(nromLoop()); // Header-only NROM profile: NTSC.
    EXPECT_TRUE(header.timing().region == Region::Ntsc);
}

TEST_CASE("Blargg reset delay follows the machine's CPU clock") {
    EXPECT_EQ(diagnostics::blarggResetDelayFor(Machine(nromLoop()).timing()), 178978u);
    EXPECT_EQ(diagnostics::blarggResetDelayFor(Machine(nromLoop(), Region::Pal).timing()), 166261u);
}

TEST_SUIT_END
