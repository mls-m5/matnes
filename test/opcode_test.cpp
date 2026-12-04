#include "mls-unit-test/unittest.h"
#include "official_opcodes.h"

#include <initializer_list>
#include <string>

namespace {
using namespace matnes::cpu;
using opcode_reference::official;

constexpr InstructionInfo::MemoryFunctionType referenceAddressHandler(MemoryMode mode) {
    switch (mode) {
    case Accumulator: return &Cpu::accumculator;
    case Immediate: return &Cpu::immediate;
    case ZeroPage: return &Cpu::zeroPage;
    case ZeroPageX: return &Cpu::zeroPageX;
    case ZeroPageY: return &Cpu::zeroPageY;
    case Absolute: return &Cpu::absolute;
    case AbsoluteX: return &Cpu::absoluteX;
    case AbsoluteY: return &Cpu::absoluteY;
    case Implied: return &Cpu::implied;
    case Relative: return &Cpu::relative;
    case _IndirectX_: return &Cpu::indirectX;
    case _Indirect_Y: return &Cpu::indirectY;
    case Indirect: return &Cpu::absoluteIndirect;
    default: return nullptr;
    }
}
constexpr bool allOfficialMatch() {
    for (const auto &expected : official) {
        const auto &actual = instructionModes[expected.opcode];
        if (actual.opCode != expected.opcode || actual.instruction != expected.instruction ||
            actual.mode != expected.mode || actual.instructionLength != expected.bytes ||
            actual.executionTime != expected.cycles || actual.conditionalCycles != expected.conditional ||
            actual.instructionFunction != expected.handler ||
            actual.memoryFunction != referenceAddressHandler(expected.mode) ||
            actual.extraPagingTime != (expected.conditional == ConditionalCycles::PageCross)) {
            return false;
        }
    }
    return true;
}
constexpr bool exactOfficialSet() {
    std::array<bool, 256> seen{};
    for (const auto &expected : official) {
        if (seen[expected.opcode]) return false;
        seen[expected.opcode] = true;
    }
    for (std::size_t code = 0; code < seen.size(); ++code) {
        if (instructionModes[code].opCode != code) return false;
        if (seen[code] != instructionModes[code].official) return false;
        if (instructionModes[code].instruction == Illegal && (instructionModes[code].instructionFunction != nullptr ||
                                                              instructionModes[code].memoryFunction != nullptr)) return false;
    }
    return true;
}
static_assert(std::size(official) == 151);
static_assert(std::size(instructionModes) == 256);
static_assert(allOfficialMatch());
static_assert(exactOfficialSet());
static_assert(InstructionInfo{0x6c, JMP, AbsoluteIndirect}.instructionLength == 3);
static_assert(InstructionInfo{0x6c, JMP, AbsoluteIndirect}.executionTime == 5);
static_assert(InstructionInfo{0x6c, JMP, AbsoluteIndirect}.memoryFunction == &Cpu::absoluteIndirect);

void program(Cpu &cpu, std::initializer_list<uint8_t> bytes) {
    uint16_t address = 0x0200;
    for (const auto byte : bytes) cpu.store(address++, byte);
    cpu.PC(0x0200);
}
// Deliberately bounded: a timing bug must fail, not hang the test runner.
void runCycles(Cpu &cpu, unsigned cycles) {
    for (unsigned i = 0; i < cycles; ++i) cpu.tick();
}
} // namespace

TEST_SUIT_BEGIN(Opcode)

TEST_CASE("All 151 official descriptors match independent reference data") {
    for (const auto &expected : official) {
        const auto &actual = instructionModes[expected.opcode];
        EXPECT_EQ(actual.opCode, expected.opcode);
        EXPECT_EQ(actual.instruction, expected.instruction);
        EXPECT_EQ(actual.mode, expected.mode);
        EXPECT_EQ(actual.instructionLength, expected.bytes);
        EXPECT_EQ(actual.executionTime, expected.cycles);
        EXPECT_TRUE(actual.conditionalCycles == expected.conditional);
        EXPECT_TRUE(actual.instructionFunction == expected.handler);
        EXPECT_TRUE(actual.memoryFunction == referenceAddressHandler(expected.mode));
    }
}

TEST_CASE("STA absolute is not STY and all three absolute stores stay distinct") {
    Cpu cpu;
    program(cpu, {0xa9, 0x42, 0xa0, 0x11, 0x8d, 0x34, 0x02,
                  0x8c, 0x35, 0x02, 0xa2, 0x33, 0x8e, 0x36, 0x02});
    runCycles(cpu, 8);
    EXPECT_EQ(cpu.peek(0x0234).value(), 0x42);
    EXPECT_EQ(cpu.PC(), 0x0207);
    EXPECT_TRUE(cpu.atInstructionBoundary());
    runCycles(cpu, 10);
    EXPECT_EQ(cpu.peek(0x0235).value(), 0x11);
    EXPECT_EQ(cpu.peek(0x0236).value(), 0x33);
    EXPECT_EQ(cpu.PC(), 0x020f);
    EXPECT_TRUE(cpu.atInstructionBoundary());
}

TEST_CASE("STA indexed-indirect fetches two bytes not an absolute operand") {
    Cpu cpu;
    cpu.store(0x24, 0x34);
    cpu.store(0x25, 0x03);
    program(cpu, {0xa2, 0x04, 0xa9, 0x42, 0x81, 0x20, 0xea});
    runCycles(cpu, 10);
    EXPECT_EQ(cpu.peek(0x0334).value(), 0x42);
    EXPECT_EQ(cpu.PC(), 0x0206);
    EXPECT_TRUE(cpu.atInstructionBoundary());
    runCycles(cpu, 2);
    EXPECT_EQ(cpu.PC(), 0x0207);
}

TEST_CASE("DEY and TXA use 88 and 8A without consuming an operand") {
    Cpu cpu;
    program(cpu, {0xa0, 0x11, 0xa2, 0x42, 0x88, 0x8a, 0xea});
    runCycles(cpu, 10);
    EXPECT_EQ(cpu.Y(), 0x10);
    EXPECT_EQ(cpu.A(), 0x42);
    EXPECT_EQ(cpu.PC(), 0x0207);
    EXPECT_TRUE(cpu.atInstructionBoundary());
}

TEST_CASE("Untaken BNE consumes its relative operand and two base cycles") {
    Cpu cpu;
    cpu.zero(true);
    program(cpu, {0xd0, 0x7f, 0xa9, 0x42});
    runCycles(cpu, 2);
    EXPECT_EQ(cpu.PC(), 0x0202);
    EXPECT_TRUE(cpu.atInstructionBoundary());
    runCycles(cpu, 2);
    EXPECT_EQ(cpu.A(), 0x42);
}

TEST_CASE("JSR has a three-byte absolute operand and six base cycles") {
    Cpu cpu;
    program(cpu, {0x20, 0x34, 0x03});
    runCycles(cpu, 6);
    EXPECT_EQ(cpu.PC(), 0x0334);
    EXPECT_TRUE(cpu.atInstructionBoundary());
}

TEST_CASE("JAM opcodes throw with PC and opcode") {
    // Unofficial opcodes that halt a real 6502; the others are emulated now.
    for (const uint8_t opcode : {uint8_t{0x02}, uint8_t{0x12}, uint8_t{0x92}, uint8_t{0xf2}}) {
        Cpu cpu;
        program(cpu, {opcode});
        bool caught = false;
        try {
            cpu.tick();
        } catch (const std::invalid_argument &error) {
            caught = true;
            const std::string message(error.what());
            EXPECT_TRUE(message.find("opcode " + std::to_string(opcode)) != std::string::npos);
            EXPECT_TRUE(message.find("address 512") != std::string::npos);
        }
        EXPECT_TRUE(caught);
        EXPECT_EQ(cpu.PC(), 0x0200);
        EXPECT_EQ(cpu.cycles(), 0u);
    }
}

TEST_SUIT_END
