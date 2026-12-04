#include "apu2a03.h"
#include "assembler_rom.h"
#include "diagnostics.h"
#include "machine.h"
#include "nes_ppu.h"
#include "mls-unit-test/unittest.h"

#include <fstream>
#include <memory>
#include <sstream>
#include <vector>

namespace {
using namespace matnes;

void clock(Apu2A03 &apu, uint64_t cycles) {
    for (uint64_t i = 0; i < cycles; ++i) apu.clockCpu();
}

// Cycles (1-based clock count) on which the frame IRQ flag is observed set,
// acknowledging by a status read after each observation.
void collectFrameIrqCycles(Region region, uint64_t cycles, std::vector<uint64_t> &seen) {
    Apu2A03 apu(region);
    for (uint64_t i = 1; i <= cycles; ++i) {
        apu.clockCpu();
        if (apu.frameIrqFlag()) {
            seen.push_back(i);
            EXPECT_TRUE(apu.irqPending());
            EXPECT_EQ((apu.readStatus() & 0x40), 0x40);
            EXPECT_TRUE(!apu.frameIrqFlag());
        }
    }
}
std::vector<uint64_t> frameIrqCycles(Region region, uint64_t cycles) {
    std::vector<uint64_t> seen;
    collectFrameIrqCycles(region, cycles, seen);
    return seen;
}

// Enable pulse 1 and load length index 0 (10), constant volume 15.
void startPulse1(Apu2A03 &apu, uint8_t duty = 2, uint16_t period = 10) {
    apu.writeRegister(0x4015, 0x01);
    apu.writeRegister(0x4000, static_cast<uint8_t>((duty << 6) | 0x3fu)); // Halt, constant volume 15.
    apu.writeRegister(0x4002, static_cast<uint8_t>(period & 0xffu));
    apu.writeRegister(0x4003, static_cast<uint8_t>((period >> 8) & 7u));
    apu.clockCpu(); // Length reloads at the end of the write cycle.
}

template <typename View> unsigned countChanges(Apu2A03 &apu, uint64_t cycles, View view) {
    unsigned changes = 0;
    auto last = view(apu);
    for (uint64_t i = 0; i < cycles; ++i) {
        apu.clockCpu();
        if (view(apu) != last) ++changes;
        last = view(apu);
    }
    return changes;
}
uint8_t pulse1Step(const Apu2A03 &apu) { return apu.pulseSequenceStep(0); }
uint8_t triangleStep(const Apu2A03 &apu) { return apu.triangleStep(); }
} // namespace

TEST_SUIT_BEGIN(Apu2A03)

TEST_CASE("Region tables: DMC rate 0 is 428 NTSC and 398 PAL CPU cycles per bit") {
    EXPECT_EQ(Apu2A03::dmcRatePeriod(Region::Ntsc, 0), 428);
    EXPECT_EQ(Apu2A03::dmcRatePeriod(Region::Pal, 0), 398);
    EXPECT_EQ(Apu2A03::noisePeriod(Region::Ntsc, 15), 4068);
    EXPECT_EQ(Apu2A03::noisePeriod(Region::Pal, 15), 3778);
    for (const Region region : {Region::Ntsc, Region::Pal}) {
        Apu2A03 apu(region);
        const uint64_t rate = Apu2A03::dmcRatePeriod(region, 0);
        while (apu.dmcOutputClocks() == 0) apu.clockCpu(); // Align to an output bit.
        clock(apu, rate * 9 - 1);
        EXPECT_EQ(apu.dmcOutputClocks(), 9u); // Then one bit every `rate` CPU cycles.
        apu.clockCpu();
        EXPECT_EQ(apu.dmcOutputClocks(), 10u);
        apu.writeRegister(0x4010, 0x0f);
        EXPECT_EQ(apu.dmcRate(), Apu2A03::dmcRatePeriod(region, 15));
        apu.writeRegister(0x4011, 0xff);
        EXPECT_EQ(apu.dmcOutput(), 0x7f);
        clock(apu, 2000); // No sample buffer (E2): silence keeps the level.
        EXPECT_EQ(apu.dmcOutput(), 0x7f);
    }
}

TEST_CASE("NTSC 4-step frame IRQ sequence from power-on") {
    const auto seen = frameIrqCycles(Region::Ntsc, 60000);
    EXPECT_TRUE(seen == (std::vector<uint64_t>{29828, 29829, 29830, 59658, 59659, 59660}));
}

TEST_CASE("PAL 4-step frame IRQ sequence from power-on") {
    const auto seen = frameIrqCycles(Region::Pal, 67000);
    EXPECT_TRUE(seen == (std::vector<uint64_t>{33252, 33253, 33254, 66506, 66507, 66508}));
}

TEST_CASE("Status read acknowledges only the frame IRQ and a 4015 write does not") {
    Apu2A03 apu;
    clock(apu, 29828);
    EXPECT_TRUE(apu.frameIrqFlag());
    apu.writeRegister(0x4015, 0x00); // Acknowledges DMC IRQ only.
    EXPECT_TRUE(apu.frameIrqFlag());
    EXPECT_EQ(apu.peekStatus(), 0x40);
    EXPECT_TRUE(apu.frameIrqFlag()); // peek has no side effect.
    EXPECT_EQ(apu.readStatus(), 0x40);
    EXPECT_TRUE(!apu.frameIrqFlag());
    EXPECT_TRUE(!apu.irqPending());
    EXPECT_EQ(apu.readStatus(), 0x00);
}

TEST_CASE("4017 inhibit clears the flag at once and 5-step mode never raises it") {
    Apu2A03 apu;
    clock(apu, 29828);
    apu.writeRegister(0x4017, 0x40);
    EXPECT_TRUE(!apu.frameIrqFlag());
    clock(apu, 70000);
    EXPECT_TRUE(!apu.frameIrqFlag());
    apu.writeRegister(0x4017, 0x80);
    clock(apu, 100000);
    EXPECT_TRUE(!apu.frameIrqFlag());
    apu.writeRegister(0x4017, 0x00); // Back to 4-step, IRQ allowed.
    clock(apu, 29828 + 4);
    EXPECT_TRUE(apu.frameIrqFlag());
}

TEST_CASE("4017 takes effect 3 cycles after a write on an odd cycle and 4 after an even one") {
    for (const bool odd : {true, false}) {
        Apu2A03 apu;
        if (odd) apu.clockCpu();
        startPulse1(apu);
        apu.writeRegister(0x4000, 0x80 | 0x1f); // Remove halt so length can count.
        apu.clockCpu();
        EXPECT_EQ((apu.cycles() & 1u), (odd ? 1u : 0u));
        const uint64_t delay = odd ? 3 : 4;
        apu.writeRegister(0x4017, 0x80); // 5-step: immediate quarter + half clock.
        clock(apu, delay - 1);
        EXPECT_EQ(apu.pulseLength(0), 10);
        apu.clockCpu();
        EXPECT_EQ(apu.pulseLength(0), 9);
        // The restarted sequence: the IRQ point is relative to the write.
        apu.writeRegister(0x4017, 0x00);
        const uint64_t at = apu.cycles();
        const uint64_t restartDelay = (at & 1u) ? 3 : 4;
        clock(apu, restartDelay + 29827);
        EXPECT_TRUE(!apu.frameIrqFlag());
        apu.clockCpu();
        EXPECT_TRUE(apu.frameIrqFlag());
    }
}

TEST_CASE("Length counters clock on 4-step half frames and stop at halt") {
    Apu2A03 apu;
    startPulse1(apu);                // 1 cycle used.
    apu.writeRegister(0x4000, 0x90); // No halt.
    clock(apu, 14913 - 2);
    EXPECT_EQ(apu.pulseLength(0), 10);
    apu.clockCpu();
    EXPECT_EQ(apu.pulseLength(0), 9);
    clock(apu, 29829 - 14913);
    EXPECT_EQ(apu.pulseLength(0), 8);
    apu.writeRegister(0x4000, 0xb0); // Halt (takes effect after this cycle).
    clock(apu, 29830 * 2);
    EXPECT_EQ(apu.pulseLength(0), 8);
}

TEST_CASE("4015 enables lengths, reports status and silences disabled channels") {
    Apu2A03 apu;
    apu.writeRegister(0x4003, 0x08); // Disabled: length load ignored.
    apu.writeRegister(0x400b, 0x08);
    apu.writeRegister(0x400f, 0x08);
    apu.clockCpu();
    EXPECT_EQ((apu.readStatus() & 0x0f), 0);
    apu.writeRegister(0x4015, 0x0f);
    for (uint16_t address : {uint16_t{0x4003}, uint16_t{0x4007}, uint16_t{0x400b}, uint16_t{0x400f}}) {
        apu.writeRegister(address, 0x08); // Length index 1 = 254.
    }
    apu.clockCpu();
    EXPECT_EQ((apu.readStatus() & 0x1f), 0x0f);
    EXPECT_EQ(apu.pulseLength(1), 254);
    EXPECT_EQ(apu.triangleLength(), 254);
    EXPECT_EQ(apu.noiseLength(), 254);
    apu.writeRegister(0x4015, 0x05); // Disable pulse 2 and noise.
    EXPECT_EQ((apu.readStatus() & 0x0f), 0x05);
    EXPECT_EQ(apu.pulseLength(1), 0);
    EXPECT_EQ(apu.noiseLength(), 0);
    apu.writeRegister(0x4004, 0xbf);
    apu.writeRegister(0x4006, 0x40);
    for (int i = 0; i < 200; ++i) {
        apu.clockCpu();
        EXPECT_EQ(apu.pulseOutput(1), 0);
    }
}

TEST_CASE("Pulse steps once per 2*(t+1) CPU cycles and mutes below period 8") {
    Apu2A03 apu;
    startPulse1(apu, 2, 10);
    EXPECT_EQ(countChanges(apu, 22 * 8 * 5, pulse1Step), 40u);
    bool high = false;
    bool low = false;
    for (int i = 0; i < 22 * 8; ++i) {
        apu.clockCpu();
        high |= apu.pulseOutput(0) == 15;
        low |= apu.pulseOutput(0) == 0;
    }
    EXPECT_TRUE(high && low);
    apu.writeRegister(0x4002, 7);
    for (int i = 0; i < 200; ++i) {
        apu.clockCpu();
        EXPECT_EQ(apu.pulseOutput(0), 0);
    }
}

TEST_CASE("$4002 keeps the sequencer phase; $4003 restarts it and the envelope") {
    Apu2A03 apu;
    startPulse1(apu, 2, 40);
    apu.writeRegister(0x4000, 0x80 | 0x0f); // Envelope (not constant), volume/period 15.
    clock(apu, 37 * 2 * 3);                 // Some steps into the sequence.
    const auto step = apu.pulseSequenceStep(0);
    EXPECT_NE(step, 0);
    apu.writeRegister(0x4002, 0x20);        // Low period byte only: no phase reset.
    EXPECT_EQ(apu.pulseSequenceStep(0), step);
    EXPECT_EQ(apu.pulsePeriod(0), 0x20);
    apu.writeRegister(0x4003, 0x00);        // High byte + length: sequencer to 0, envelope restarts.
    EXPECT_EQ(apu.pulseSequenceStep(0), 0);
    clock(apu, 7457);                       // Next quarter frame reloads decay to 15.
    EXPECT_EQ(apu.pulseEnvelope(0), 15);
}

TEST_CASE("Sweep: pulse 1 subtracts one more than pulse 2 and overflow mutes") {
    Apu2A03 apu;
    apu.writeRegister(0x4015, 0x03);
    for (const uint16_t base : {uint16_t{0x4000}, uint16_t{0x4004}}) {
        apu.writeRegister(base, 0xbf);
        apu.writeRegister(static_cast<uint16_t>(base + 1), 0x89); // Enabled, period 0, negate, shift 1.
        apu.writeRegister(static_cast<uint16_t>(base + 2), 0x00);
        apu.writeRegister(static_cast<uint16_t>(base + 3), 0x01); // Period 0x100.
    }
    clock(apu, 14913);
    EXPECT_EQ(apu.pulsePeriod(0), 0x7f);
    EXPECT_EQ(apu.pulsePeriod(1), 0x80);

    Apu2A03 up;
    up.writeRegister(0x4015, 0x01);
    up.writeRegister(0x4000, 0xbf);
    up.writeRegister(0x4001, 0x81); // Enabled, period 0, add, shift 1.
    up.writeRegister(0x4002, 0x00);
    up.writeRegister(0x4003, 0x01);
    clock(up, 14913);
    EXPECT_EQ(up.pulsePeriod(0), 0x180);
    clock(up, 29829 - 14913);
    EXPECT_EQ(up.pulsePeriod(0), 0x240);

    Apu2A03 overflow;
    overflow.writeRegister(0x4015, 0x01);
    overflow.writeRegister(0x4000, 0xbf);
    overflow.writeRegister(0x4001, 0x01); // Sweep disabled; target 0x900 still mutes.
    overflow.writeRegister(0x4002, 0x00);
    overflow.writeRegister(0x4003, 0x06);
    for (int i = 0; i < 2000; ++i) {
        overflow.clockCpu();
        EXPECT_EQ(overflow.pulseOutput(0), 0);
    }
    clock(overflow, 30000);
    EXPECT_EQ(overflow.pulsePeriod(0), 0x600);
}

TEST_CASE("Envelope decays once per quarter frame and loops when asked") {
    Apu2A03 apu;
    apu.writeRegister(0x4015, 0x01);
    apu.writeRegister(0x4000, 0x00); // Divider period 0, decay, no loop.
    apu.writeRegister(0x4003, 0x00);
    clock(apu, 7457);
    EXPECT_EQ(apu.pulseEnvelope(0), 15); // Start flag: reload to 15.
    clock(apu, 14913 - 7457);
    EXPECT_EQ(apu.pulseEnvelope(0), 14);
    for (int i = 0; i < 40; ++i) clock(apu, 7457);
    EXPECT_EQ(apu.pulseEnvelope(0), 0);
    apu.writeRegister(0x4000, 0x20); // Loop.
    clock(apu, 29830);
    EXPECT_GT(apu.pulseEnvelope(0), 10);
}

TEST_CASE("Triangle steps 32 times per 32*(t+1) cycles only with linear and length non-zero") {
    Apu2A03 apu;
    apu.writeRegister(0x4015, 0x04);
    apu.writeRegister(0x4008, 0x81); // Control set: linear reload every quarter, value 1.
    apu.writeRegister(0x400a, 9);
    apu.writeRegister(0x400b, 0x08);
    EXPECT_EQ(countChanges(apu, 7457, triangleStep), 0u); // Linear 0 until the first quarter.
    EXPECT_EQ(apu.triangleLinear(), 1);
    EXPECT_EQ(countChanges(apu, 320, triangleStep), 32u);

    apu.writeRegister(0x4008, 0x01); // Control clear: one reload, then count down to 0.
    apu.writeRegister(0x400b, 0x08);
    clock(apu, 14913 - 7457 - 320);
    EXPECT_EQ(apu.triangleLinear(), 1); // Reloaded at this quarter.
    clock(apu, 22371 - 14913);
    EXPECT_EQ(apu.triangleLinear(), 0);
    EXPECT_EQ(countChanges(apu, 1000, triangleStep), 0u);
}

TEST_CASE("Noise LFSR: long mode repeats after 32767 shifts and short mode after 93") {
    for (const bool shortMode : {false, true}) {
        Apu2A03 apu;
        apu.writeRegister(0x400e, shortMode ? 0x80 : 0x00); // Period index 0: 4 CPU cycles.
        const uint64_t shifts = shortMode ? 93 : 32767;
        clock(apu, 1); // Align to the first APU cycle.
        EXPECT_EQ(apu.noiseShiftRegister(), 1);
        uint64_t firstRepeat = 0;
        for (uint64_t i = 1; i <= shifts * 4 && firstRepeat == 0; ++i) {
            apu.clockCpu();
            if (apu.noiseShiftRegister() == 1) firstRepeat = i;
        }
        // Timer starts at 0: shift n happens on CPU cycle 4n-3 after alignment.
        EXPECT_EQ(firstRepeat, shifts * 4 - 3);
    }
}

TEST_CASE("Noise output is silenced by length zero or LFSR bit 0") {
    Apu2A03 apu;
    apu.writeRegister(0x400c, 0x3f);
    apu.writeRegister(0x400e, 0x00);
    apu.writeRegister(0x400f, 0x08); // Disabled: no length.
    for (int i = 0; i < 400; ++i) {
        apu.clockCpu();
        EXPECT_EQ(apu.noiseOutput(), 0);
    }
    apu.writeRegister(0x4015, 0x08);
    apu.writeRegister(0x400f, 0x08);
    bool loud = false;
    for (int i = 0; i < 400; ++i) {
        apu.clockCpu();
        const auto out = apu.noiseOutput();
        EXPECT_TRUE(out == 0 || out == 15);
        EXPECT_TRUE(out == 0 || (apu.noiseShiftRegister() & 1u) == 0);
        loud |= out == 15;
    }
    EXPECT_TRUE(loud);
}

TEST_CASE("Unused and unrelated register addresses change nothing") {
    Apu2A03 apu;
    apu.writeRegister(0x4009, 0xff);
    apu.writeRegister(0x400d, 0xff);
    apu.writeRegister(0x4014, 0xff);
    apu.writeRegister(0x4016, 0xff);
    EXPECT_EQ(apu.peekStatus(), 0);
    clock(apu, 100);
    EXPECT_EQ(apu.peekStatus(), 0);
}

TEST_CASE("Integration: frame IRQ reaches the CPU and a 4015 read acknowledges it") {
    // Original synthetic NROM program: count frame IRQs in $10.
    std::istringstream source(R"(
.org $C000
reset:
    CLI
loop:
    JMP loop
irq:
    INC $10
    LDA $4015
    RTI
.org $FFFA
.word irq, reset, irq
)");
    for (const Region region : {Region::Ntsc, Region::Pal}) {
        std::istringstream program(source.str());
        auto cartridge = std::make_unique<Cartridge>(assembleNrom(program));
        auto apu = std::make_unique<Apu2A03>(region);
        Machine machine(std::move(cartridge), std::make_unique<PpuClockCounter>(), std::move(apu), nullptr, region);
        const uint64_t period = region == Region::Pal ? 33254 : 29830;
        while (machine.clocks().cpuCycles < period - 10) machine.tickCpuCycle();
        EXPECT_EQ(machine.peek(0x10).value(), 0);
        while (machine.clocks().cpuCycles < period + 40) machine.tickCpuCycle();
        EXPECT_EQ(machine.peek(0x10).value(), 1); // One IRQ despite the flag being set on three cycles.
        while (machine.clocks().cpuCycles < 2 * period + 40) machine.tickCpuCycle();
        EXPECT_EQ(machine.peek(0x10).value(), 2);
        EXPECT_TRUE(!machine.apuClock().irqPending());
    }
}

TEST_CASE("TROM apu detects an APU without length counters or frame IRQ") {
    // assembleFile: the program includes ../lib/trom.asm and font.chr.
    // The counting test double answers $4015 with zero: check 2 must fail.
    Machine stub(std::make_unique<Cartridge>(buildNromAssembly(assembleFile(MATNES_TROM_APU))), std::make_unique<NesPpu>(),
                 std::make_unique<ApuClockCounter>());
    const auto result = diagnostics::runBlargg(stub, 1000000);
    EXPECT_TRUE(result.outcome == diagnostics::Outcome::Fail);
    EXPECT_EQ(result.message, std::string("Blargg status 2"));
    EXPECT_TRUE(result.text.find("Failed") != std::string::npos);
}

TEST_CASE("Reset button: $4015 cleared, frame IRQ cleared, the last $4017 value written again") {
    Apu2A03 apu(Region::Ntsc);
    apu.writeRegister(0x4015, 0x0f);
    apu.writeRegister(0x4003, 0x08); // Pulse 1 length loaded.
    apu.writeRegister(0x4017, 0x80); // Five-step mode, IRQ allowed.
    for (int i = 0; i < 10; ++i) apu.clockCpu();
    EXPECT_TRUE((apu.peekStatus() & 0x01u) != 0);
    apu.writeRegister(0x4017, 0x00); // Four-step: the frame IRQ comes.
    for (int i = 0; i < 30000; ++i) apu.clockCpu();
    EXPECT_TRUE(apu.frameIrqFlag());
    apu.writeRegister(0x4003, 0x08);
    apu.reset();
    EXPECT_TRUE(!apu.frameIrqFlag());
    EXPECT_EQ((apu.peekStatus() & 0x1fu), 0u);
    // $00 written again: four-step mode with IRQs, so the flag returns
    // after a full sequence (not before).
    for (int i = 0; i < 29000; ++i) apu.clockCpu();
    EXPECT_TRUE(!apu.frameIrqFlag());
    for (int i = 0; i < 1000; ++i) apu.clockCpu();
    EXPECT_TRUE(apu.frameIrqFlag());
}

TEST_SUIT_END
