#include "mls-unit-test/unittest.h"
#include "nrom.h"

#include <vector>

namespace {
constexpr bool ramPeekMirrors() {
    matnes::Bus bus;
    bus.write(0x10, 0x42);
    return bus.peek(0x10) == 0x42 && bus.peek(0x810) == 0x42 &&
           bus.peek(0x1010) == 0x42 && bus.peek(0x1810) == 0x42 &&
           !bus.peek(0x2000);
}
static_assert(ramPeekMirrors());
static_assert(matnes::cpu::Cpu{}.instructionTrace()->cycle == 0);

class ReadSensitive : public matnes::IBusComponent {
public:
    int reads = 0;
    bool write(uint16_t, uint8_t) override { return false; }
    std::optional<uint8_t> read(uint16_t address) override {
        if (address != 0x2002 && address != 0x4016) return std::nullopt;
        ++reads;
        return 0x80;
    }
    std::optional<uint8_t> peek(uint16_t address) const override {
        if (address == 0x2002 || address == 0x4016) return 0x80;
        return std::nullopt;
    }
};
class NoPeek : public matnes::IBusComponent {
public:
    int reads = 0;
    bool write(uint16_t, uint8_t) override { return false; }
    std::optional<uint8_t> read(uint16_t) override { ++reads; return 0xea; }
};
}

TEST_SUIT_BEGIN(Trace)

TEST_CASE("Trace observes pre-fetch state and repeats deterministically") {
    std::vector<matnes::cpu::Cpu::InstructionTrace> first;
    for (int run = 0; run < 2; ++run) {
        matnes::NromMachine machine(matnes::cartrige::loadRom(MATNES_EXAMPLE_ROM));
        std::vector<matnes::cpu::Cpu::InstructionTrace> trace;
        for (int cycle = 0; cycle < 8; ++cycle) {
            if (const auto entry = machine.cpu().instructionTrace()) trace.push_back(*entry);
            machine.tick();
            if (cycle == 4) {
                EXPECT_EQ(machine.cpu().peek(0x10).value(), 0x42);
                EXPECT_TRUE(machine.cpu().atInstructionBoundary());
            }
        }
        EXPECT_EQ(trace.size(), 3u);
        EXPECT_EQ(trace[0].cycle, 7u);
        EXPECT_EQ(trace[0].pc, 0xc123);
        EXPECT_EQ(trace[0].opcode.value(), 0xa9);
        EXPECT_EQ(trace[0].a, 0);
        EXPECT_EQ(trace[1].cycle, 9u);
        EXPECT_EQ(trace[1].pc, 0xc125);
        EXPECT_EQ(trace[1].opcode.value(), 0x85);
        EXPECT_EQ(trace[1].a, 0x42);
        EXPECT_EQ(trace[2].cycle, 12u);
        EXPECT_EQ(trace[2].pc, 0xc127);
        EXPECT_EQ(trace[2].opcode.value(), 0x4c);
        EXPECT_EQ(machine.cpu().cycles(), 15u);
        if (run == 0) first = trace;
        else EXPECT_TRUE(first == trace);
    }
}

TEST_CASE("Debugger reads never acknowledge registers or shift controllers") {
    matnes::cpu::Cpu cpu;
    ReadSensitive device;
    EXPECT_TRUE(cpu.connect(device));
    for (const uint16_t address : {uint16_t{0x2002}, uint16_t{0x4016}}) {
        const auto previousReads = device.reads;
        cpu.PC(address);
        EXPECT_EQ(cpu.peek(address).value(), 0x80);
        EXPECT_EQ(cpu.instructionTrace()->opcode.value(), 0x80);
        EXPECT_EQ(device.reads, previousReads);
        EXPECT_EQ(cpu.ramBig(address), 0x80);
    }
    EXPECT_EQ(device.reads, 2);
}

TEST_CASE("Missing component peek does not fall back to read") {
    matnes::cpu::Cpu cpu;
    NoPeek device;
    EXPECT_TRUE(cpu.connect(device));
    cpu.PC(0x8000);
    EXPECT_TRUE(!cpu.peek(0x8000));
    EXPECT_TRUE(!cpu.instructionTrace()->opcode);
    EXPECT_EQ(device.reads, 0);
}

TEST_SUIT_END
