#include "machine.h"
#include "mls-unit-test/unittest.h"
#include "nrom.h"

#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
using namespace matnes;
static_assert(std::is_same_v<Machine, NromMachine>);
static_assert(!std::is_move_constructible_v<Machine>);
cartrige::RomData testRom() {
    cartrige::RomData rom;
    rom.progRomData.assign(16384, 0);
    rom.progRomData[0] = static_cast<char>(0xea);
    rom.progRomData[1] = 0x4c;
    rom.progRomData[2] = 0;
    rom.progRomData[3] = static_cast<char>(0xc0);
    rom.progRomData[0x3ffc] = 0;
    rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
    return rom;
}
class MapperDouble final : public IMapper {
public:
    explicit MapperDouble(std::vector<char> &events) : _events(events) {
        bytes[0xc000] = 0xea;
        bytes[0xc001] = 0x4c;
        bytes[0xc002] = 0;
        bytes[0xc003] = 0xc0;
        bytes[0xfffc] = 0;
        bytes[0xfffd] = 0xc0;
        bytes[0xfffa] = 0;
        bytes[0xfffb] = 0xc2;
        bytes[0xfffe] = 0;
        bytes[0xffff] = 0xc1;
        bytes[0xc100] = 0x40; // IRQ handler RTI.
        bytes[0xc200] = 0xea; // NMI target.
    }
    bool write(uint16_t a, uint8_t value) override {
        if (a < 0x6000) return false;
        bytes[a] = value;
        return true;
    }
    std::optional<uint8_t> read(uint16_t a) override { return peek(a); }
    std::optional<uint8_t> peek(uint16_t a) const override { return a >= 0x6000 ? std::optional{bytes[a]} : std::nullopt; }
    std::optional<uint8_t> ppuRead(uint16_t a) override { return ppuPeek(a); }
    bool ppuWrite(uint16_t, uint8_t) override { return false; }
    std::optional<uint8_t> ppuPeek(uint16_t a) const override {
        return a < 0x2000 ? std::optional{static_cast<uint8_t>(clocks & 0xffu)} : std::nullopt;
    }
    uint8_t ciramPage(uint16_t) const override { return 0; }
    void clockCpu() override { ++clocks; _events.push_back('M'); }
    bool irqPending() const override { return irq; }
    std::vector<uint8_t> bytes = std::vector<uint8_t>(65536);
    uint64_t clocks = 0;
    bool irq = false;
private:
    std::vector<char> &_events;
};
class PpuDouble final : public IPpu {
public:
    explicit PpuDouble(std::vector<char> &events) : _events(events) {}
    void clockDot(Cartridge &cartridge) override {
        ++dots;
        _events.push_back('P');
        _nmi = dots == pulseAt;
        if (dots == publishAt) ++frames;
        if (sampleChr) sampledChr = cartridge.ppuRead(0).value();
    }
    bool nmiAsserted() const override { return _nmi; }
    uint64_t frameNumber() const override { return frames; }
    void writeRegister(uint8_t, uint8_t) override {}
    uint8_t readRegister(uint8_t) override { return 0; }
    std::optional<uint8_t> peekRegister(uint8_t) const override { return 0; }
    uint64_t dots = 0;
    uint64_t frames = 0;
    uint64_t pulseAt = 0;
    uint64_t publishAt = 0;
    bool sampleChr = false;
    uint8_t sampledChr = 0;
private:
    std::vector<char> &_events;
    bool _nmi = false;
};
class ApuDouble final : public IApu {
public:
    explicit ApuDouble(std::vector<char> &events) : _events(events) {}
    void clockCpu() override { ++clocks; _events.push_back('A'); }
    bool irqPending() const override { return irq; }
    void writeRegister(uint16_t, uint8_t) override {}
    uint8_t readStatus() override { return 0; }
    uint8_t peekStatus() const override { return 0; }
    uint64_t clocks = 0;
    bool irq = false;
private:
    std::vector<char> &_events;
};
class BusLog final : public IBusObserver {
public:
    explicit BusLog(std::vector<char> &events) : _events(events) {}
    void onRead(uint16_t, uint8_t) override { _events.push_back('B'); ++accesses; }
    void onWrite(uint16_t, uint8_t) override { _events.push_back('B'); ++accesses; }
    uint64_t accesses = 0;
private:
    std::vector<char> &_events;
};
struct Rig {
    std::vector<char> events;
    BusLog bus{events};
    MapperDouble *mapper = nullptr;
    PpuDouble *ppu = nullptr;
    ApuDouble *apu = nullptr;
    std::unique_ptr<Machine> machine;
    Rig() {
        auto m = std::make_unique<MapperDouble>(events);
        mapper = m.get();
        auto p = std::make_unique<PpuDouble>(events);
        ppu = p.get();
        auto a = std::make_unique<ApuDouble>(events);
        apu = a.get();
        auto cartridge = std::make_unique<Cartridge>(testRom(), std::move(m));
        machine = std::make_unique<Machine>(std::move(cartridge), std::move(p), std::move(a));
        machine->observeBus(&bus);
        events.clear();
    }
    void ticks(unsigned n) { for (unsigned i = 0; i < n; ++i) machine->tickCpuCycle(); }
};
}

TEST_SUIT_BEGIN(Machine)

TEST_CASE("Cold reset clocks all devices through the same seven CPU cycles") {
    Rig rig;
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc000);
    EXPECT_EQ(rig.machine->cpu().stack(), 0xfd);
    EXPECT_EQ(rig.machine->cpu().cycles(), 7u);
    EXPECT_EQ(rig.machine->clocks().cpuCycles, 7u);
    EXPECT_EQ(rig.machine->clocks().mapperCycles, 7u);
    EXPECT_EQ(rig.machine->clocks().apuCycles, 7u);
    EXPECT_EQ(rig.machine->clocks().ppuDots, 21u);
    EXPECT_EQ(rig.mapper->clocks, 7u);
    EXPECT_EQ(rig.apu->clocks, 7u);
    EXPECT_EQ(rig.ppu->dots, 21u);
}

TEST_CASE("1000 program CPU cycles mean 3000 dots and 1000 actual mapper APU clocks") {
    Rig rig;
    rig.ticks(1000);
    EXPECT_EQ(rig.machine->clocks().cpuCycles, 1007u);
    EXPECT_EQ(rig.machine->cpu().cycles(), 1007u);
    EXPECT_EQ(rig.machine->clocks().mapperCycles, 1007u);
    EXPECT_EQ(rig.machine->clocks().apuCycles, 1007u);
    EXPECT_EQ(rig.machine->clocks().ppuDots, 3021u);
    EXPECT_EQ(rig.mapper->clocks, 1007u);
    EXPECT_EQ(rig.apu->clocks, 1007u);
    EXPECT_EQ(rig.ppu->dots, 3021u);
    EXPECT_EQ(rig.bus.accesses, 1000u);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc000);
}

TEST_CASE("Every cycle orders CPU bus mapper APU and three PPU dots deterministically") {
    Rig rig;
    rig.ppu->sampleChr = true;
    rig.ticks(1);
    EXPECT_TRUE(rig.events == std::vector<char>({'B', 'M', 'A', 'P', 'P', 'P'}));
    EXPECT_EQ(rig.ppu->sampledChr, 8); // PPU saw mapper state after this cycle's clock.
    rig.events.clear();
    rig.machine->stallCpuCycles(1);
    rig.ticks(1);
    EXPECT_TRUE(rig.events == std::vector<char>({'M', 'A', 'P', 'P', 'P'}));
}

TEST_CASE("1000 held CPU cycles preserve a partial instruction but clock all devices and elapsed time") {
    Rig rig;
    rig.mapper->bytes[0xc000] = 0xa9;
    rig.mapper->bytes[0xc001] = 0x42;
    rig.ticks(1); // Only opcode fetched.
    EXPECT_EQ(rig.machine->cpu().A(), 0);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc001);
    rig.machine->stallCpuCycles(400);
    rig.machine->stallCpuCycles(600);
    rig.ticks(1000);
    EXPECT_EQ(rig.machine->cpu().A(), 0);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc001);
    EXPECT_TRUE(!rig.machine->cpu().atInstructionBoundary());
    EXPECT_EQ(rig.machine->cpu().cycles(), 1008u);
    EXPECT_EQ(rig.machine->clocks().cpuCycles, 1008u);
    EXPECT_EQ(rig.machine->clocks().ppuDots, 3024u);
    EXPECT_EQ(rig.mapper->clocks, 1008u);
    EXPECT_EQ(rig.apu->clocks, 1008u);
    EXPECT_EQ(rig.ppu->dots, 3024u);
    EXPECT_EQ(rig.bus.accesses, 1u);
    EXPECT_EQ(rig.machine->stalledCyclesRemaining(), 0u);
    rig.ticks(1);
    EXPECT_EQ(rig.machine->cpu().A(), 0x42);
    EXPECT_EQ(rig.bus.accesses, 2u);
    EXPECT_TRUE(rig.machine->cpu().atInstructionBoundary());
}

TEST_CASE("Machine prefetch trace excludes externally held fetch boundaries") {
    Rig rig;
    EXPECT_TRUE(rig.machine->instructionTrace().has_value());
    rig.machine->stallCpuCycles(2);
    EXPECT_TRUE(!rig.machine->instructionTrace());
    rig.ticks(1);
    EXPECT_TRUE(!rig.machine->instructionTrace());
    rig.ticks(1);
    EXPECT_EQ(rig.machine->instructionTrace()->cycle, 9u);
    EXPECT_EQ(rig.bus.accesses, 0u);
    rig.ticks(1);
    EXPECT_EQ(rig.bus.accesses, 1u);
}

TEST_CASE("Warm reset advances peripherals without restarting their clocks") {
    Rig rig;
    rig.ticks(5);
    rig.machine->requestReset();
    rig.ticks(7);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc000);
    EXPECT_EQ(rig.machine->cpu().stack(), 0xfa);
    EXPECT_EQ(rig.machine->clocks().cpuCycles, 19u);
    EXPECT_EQ(rig.mapper->clocks, 19u);
    EXPECT_EQ(rig.apu->clocks, 19u);
    EXPECT_EQ(rig.ppu->dots, 57u);
}

TEST_CASE("Machine peek and prefetch trace do not clock devices or perform bus reads") {
    Rig rig;
    EXPECT_EQ(rig.machine->peek(0).value(), 0);
    EXPECT_EQ(rig.machine->peek(0xc000).value(), 0xea);
    EXPECT_EQ(rig.machine->peek(0x2002).value(), 0); // Decoded to the PPU double's peekRegister.
    EXPECT_EQ(rig.machine->cpu().instructionTrace()->cycle, 7u);
    EXPECT_TRUE(rig.events.empty());
    EXPECT_EQ(rig.bus.accesses, 0u);
    EXPECT_EQ(rig.machine->clocks().cpuCycles, 7u);
}

TEST_CASE("NMI assertion and deassertion within three dots survives CPU hold") {
    Rig rig;
    rig.ppu->pulseAt = rig.ppu->dots + 1;
    rig.machine->stallCpuCycles(2);
    rig.ticks(2);
    EXPECT_TRUE(!rig.ppu->nmiAsserted());
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc000);
    rig.ticks(2); // NOP polls the latched edge after hold ends.
    EXPECT_EQ(rig.machine->cpu().stack(), 0xfd);
    rig.ticks(7);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc200);
    EXPECT_EQ(rig.machine->cpu().stack(), 0xfa);
}

TEST_CASE("Mapper and APU IRQ levels are combined without one source clearing the other") {
    Rig rig;
    rig.mapper->bytes[0xc000] = 0x58; // CLI
    rig.mapper->bytes[0xc001] = 0xea;
    rig.mapper->bytes[0xc002] = 0x4c;
    rig.mapper->bytes[0xc003] = 1;
    rig.mapper->bytes[0xc004] = 0xc0;
    rig.mapper->irq = true;
    rig.ticks(4); // CLI delay, then NOP polls mapper IRQ.
    EXPECT_EQ(rig.machine->cpu().stack(), 0xfd);
    rig.ticks(7);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc100);
    rig.mapper->irq = false;
    rig.apu->irq = true;
    rig.ticks(6); // RTI polls the still-asserted APU source.
    rig.ticks(7);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc100);
    rig.apu->irq = false;
    rig.ticks(6);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc002);
    rig.ticks(3);
    EXPECT_EQ(rig.machine->cpu().PC(), 0xc001); // JMP, not another IRQ.
}

TEST_CASE("runUntilFrame is bounded and advances devices even through hold") {
    Rig rig;
    rig.ppu->publishAt = rig.ppu->dots + 9;
    EXPECT_TRUE(!rig.machine->runUntilFrame(0));
    EXPECT_EQ(rig.machine->clocks().cpuCycles, 7u);
    EXPECT_TRUE(!rig.machine->runUntilFrame(2));
    EXPECT_EQ(rig.machine->clocks().cpuCycles, 9u);
    EXPECT_TRUE(rig.machine->runUntilFrame(1));
    EXPECT_EQ(rig.ppu->frames, 1u);
    rig.ppu->publishAt = rig.ppu->dots + 6;
    const auto pc = rig.machine->cpu().PC();
    rig.machine->stallCpuCycles(10);
    EXPECT_TRUE(rig.machine->runUntilFrame(2));
    EXPECT_EQ(rig.machine->cpu().PC(), pc);
    EXPECT_EQ(rig.machine->stalledCyclesRemaining(), 8u);
    EXPECT_EQ(rig.ppu->frames, 2u);
}

TEST_CASE("Default peripheral counters never fabricate a completed frame or audio IRQ") {
    Machine machine(testRom());
    EXPECT_TRUE(!machine.runUntilFrame(20));
    EXPECT_EQ(machine.clocks().cpuCycles, 27u);
    EXPECT_EQ(machine.clocks().mapperCycles, 27u);
    EXPECT_EQ(machine.clocks().apuCycles, 27u);
    EXPECT_EQ(machine.clocks().ppuDots, 81u);
    EXPECT_EQ(machine.ppuClock().frameNumber(), 0u);
    EXPECT_TRUE(!machine.apuClock().irqPending());
    EXPECT_TRUE(!machine.cartridge().irqPending());
}

TEST_CASE("Invalid owned components and overflowing stall requests fail explicitly") {
    EXPECT_THROW((Machine{std::unique_ptr<Cartridge>{}, std::make_unique<PpuClockCounter>(), std::make_unique<ApuClockCounter>()}), std::invalid_argument);
    Rig rig;
    rig.machine->stallCpuCycles(std::numeric_limits<uint64_t>::max());
    EXPECT_THROW(rig.machine->stallCpuCycles(1), std::overflow_error);
    EXPECT_EQ(rig.machine->stalledCyclesRemaining(), std::numeric_limits<uint64_t>::max());
}

TEST_SUIT_END
