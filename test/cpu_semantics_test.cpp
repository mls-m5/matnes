#include "cpu.h"
#include "mls-unit-test/unittest.h"

#include <array>
#include <initializer_list>
#include <vector>

namespace {
using namespace matnes::cpu;
static_assert(getLow(0xabcd) == 0xcd && getHigh(0xabcd) == 0xab);
static_assert(toSigned(0xfe) == -2 && toSigned(0x80) == -128 && toSigned(0x7f) == 127);
static_assert(wrapByte(0x100) == 0 && wrapAddress(-1) == 0xffff);
static_assert(stackAddress(0xff) == 0x01ff);
static_assert(indirectHighAddress(0x12ff) == 0x1200);
static_assert(indirectHighAddress(0xffff) == 0xff00);
static_assert(addWithCarry(0x7f, 1, false).value == 0x80);
static_assert(addWithCarry(0x7f, 1, false).overflow);
static_assert(!addWithCarry(0x7f, 1, false).carry);
static_assert(addWithCarry(0xff, 1, false).carry);
static_assert(addWithCarry(0xff, 1, false).value == 0);
static_assert(subtractWithCarry(0, 1, true).value == 0xff);
static_assert(!subtractWithCarry(0, 1, true).carry);
static_assert(subtractWithCarry(0x80, 1, true).overflow);
constexpr bool stackWrap() {
    Cpu cpu;
    cpu.S(0);
    cpu.push(0x12);
    cpu.push(0x34);
    if (cpu.S() != 0xfe || cpu.peek(0x100) != 0x12 || cpu.peek(0x1ff) != 0x34) return false;
    return cpu.pull() == 0x34 && cpu.pull() == 0x12 && cpu.S() == 0;
}
static_assert(stackWrap());

void program(Cpu &cpu, std::initializer_list<uint8_t> bytes, uint16_t pc = 0x0200) {
    uint16_t address = pc;
    for (const auto byte : bytes) {
        cpu.store(address, byte);
        address = wrapAddress(int{address} + 1);
    }
    cpu.PC(pc);
}
void run(Cpu &cpu, unsigned cycles) {
    for (unsigned i = 0; i < cycles; ++i) cpu.tick();
}
// CPU RAM still belongs to Bus; this fixture supplies the rest of the address
// space, including vectors and fetches at $FFFF, without an assembler or ROM.
class UpperMemory : public matnes::IBusComponent {
public:
    // Keep the 64 KiB fixture off the small default WebAssembly stack.
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x10000);
    bool write(uint16_t address, uint8_t value) override { bytes[address] = value; return true; }
    std::optional<uint8_t> read(uint16_t address) override { return bytes[address]; }
    std::optional<uint8_t> peek(uint16_t address) const override { return bytes[address]; }
};
}

TEST_SUIT_BEGIN(CpuSemantics)
using ::run; // Do not resolve the test framework's inherited run() method.

TEST_CASE("Binary arithmetic helpers exhaust all operands and both carry inputs") {
    for (unsigned a = 0; a < 256; ++a) {
        for (unsigned b = 0; b < 256; ++b) {
            for (unsigned carry = 0; carry < 2; ++carry) {
                const auto add = addWithCarry(static_cast<uint8_t>(a), static_cast<uint8_t>(b), carry != 0);
                const auto sub = subtractWithCarry(static_cast<uint8_t>(a), static_cast<uint8_t>(b), carry != 0);
                const int signedA = a < 128 ? static_cast<int>(a) : static_cast<int>(a) - 256;
                const int signedB = b < 128 ? static_cast<int>(b) : static_cast<int>(b) - 256;
                const int signedSum = signedA + signedB + static_cast<int>(carry);
                const int signedDifference = signedA - signedB - (1 - static_cast<int>(carry));
                const int difference = static_cast<int>(a) - static_cast<int>(b) - (1 - static_cast<int>(carry));
                EXPECT_EQ(add.value, (a + b + carry) % 256);
                EXPECT_EQ(add.carry, (a + b + carry >= 256));
                EXPECT_EQ(add.overflow, (signedSum < -128 || signedSum > 127));
                EXPECT_EQ(sub.value, (difference + 256) % 256);
                EXPECT_EQ(sub.carry, (difference >= 0));
                EXPECT_EQ(sub.overflow, (signedDifference < -128 || signedDifference > 127));
            }
        }
    }
}

TEST_CASE("ADC and SBC execute bytes with binary arithmetic even when D is set") {
    struct Vector { uint8_t opcode, a, operand; bool carry; uint8_t result; bool c, v; };
    constexpr Vector vectors[] = {
        {0x69, 0x7f, 1, false, 0x80, false, true},
        {0x69, 0xff, 1, false, 0, true, false},
        {0x69, 0x80, 0x80, false, 0, true, true},
        {0x69, 0x7f, 0, true, 0x80, false, true},
        {0x69, 0, 0, false, 0, false, false},
        {0xe9, 0, 1, true, 0xff, false, false},
        {0xe9, 0, 0, false, 0xff, false, false},
        {0xe9, 0x80, 1, true, 0x7f, true, true},
        {0xe9, 0x7f, 0xff, true, 0x80, false, true},
        {0xe9, 0x42, 0x42, true, 0, true, false},
    };
    for (const auto &v : vectors) {
        Cpu cpu;
        cpu.status(0x24);
        program(cpu, {0xa9, v.a, 0xf8, static_cast<uint8_t>(v.carry ? 0x38 : 0x18), v.opcode, v.operand});
        run(cpu, 8);
        EXPECT_EQ(cpu.A(), v.result);
        EXPECT_EQ(cpu.carry(), v.c);
        EXPECT_EQ(cpu.overflowFlag(), v.v);
        EXPECT_EQ(cpu.zero(), (v.result == 0));
        EXPECT_EQ(cpu.signFlag(), ((v.result & 0x80) != 0));
        EXPECT_TRUE(cpu.decimalFlag());
        EXPECT_TRUE(cpu.disableInterupts());
        EXPECT_TRUE(cpu.atInstructionBoundary());
    }
}

TEST_CASE("CMP CPX CPY set carry on greater or equal and preserve overflow") {
    for (const uint8_t compare : {uint8_t{0xc9}, uint8_t{0xe0}, uint8_t{0xc0}}) {
        const uint8_t load = compare == 0xc9 ? 0xa9 : (compare == 0xe0 ? 0xa2 : 0xa0);
        for (const uint8_t operand : {uint8_t{0x41}, uint8_t{0x42}, uint8_t{0x43}}) {
            Cpu cpu;
            cpu.overflowFlag(true);
            program(cpu, {load, 0x42, compare, operand});
            run(cpu, 4);
            EXPECT_EQ(cpu.carry(), (0x42 >= operand));
            EXPECT_EQ(cpu.zero(), (0x42 == operand));
            EXPECT_EQ(cpu.signFlag(), (operand == 0x43));
            EXPECT_TRUE(cpu.overflowFlag());
        }
    }
}

TEST_CASE("BIT takes Z from A AND M and N V from memory without touching A C") {
    for (const uint8_t operand : {uint8_t{0xc0}, uint8_t{0x40}, uint8_t{0x01}}) {
        Cpu cpu;
        cpu.carry(true);
        cpu.store(0x10, operand);
        program(cpu, {0xa9, 1, 0x24, 0x10});
        run(cpu, 5);
        EXPECT_EQ(cpu.A(), 1);
        EXPECT_TRUE(cpu.carry());
        EXPECT_EQ(cpu.zero(), ((operand & 1) == 0));
        EXPECT_EQ(cpu.signFlag(), ((operand & 0x80) != 0));
        EXPECT_EQ(cpu.overflowFlag(), ((operand & 0x40) != 0));
    }
}

TEST_CASE("Shifts rotates and increment decrement update carry and NZ") {
    struct Vector { uint8_t opcode, input; bool carry; uint8_t result; bool outCarry; };
    constexpr Vector shifts[] = {
        {0x0a, 0x80, false, 0, true}, {0x4a, 2, true, 1, false},
        {0x4a, 1, false, 0, true}, {0x2a, 0x80, true, 1, true},
        {0x6a, 0, true, 0x80, false}, {0x6a, 1, false, 0, true},
    };
    for (const auto &v : shifts) {
        Cpu cpu;
        cpu.carry(v.carry);
        program(cpu, {0xa9, v.input, v.opcode});
        run(cpu, 4);
        EXPECT_EQ(cpu.A(), v.result);
        EXPECT_EQ(cpu.carry(), v.outCarry);
        EXPECT_EQ(cpu.zero(), (v.result == 0));
        EXPECT_EQ(cpu.signFlag(), ((v.result & 0x80) != 0));
    }
    Cpu cpu;
    cpu.store(0x10, 0xff);
    program(cpu, {0xe6, 0x10, 0xc6, 0x10, 0xa2, 0, 0xca, 0xe8, 0xa0, 1, 0x88});
    run(cpu, 5);
    EXPECT_EQ(cpu.peek(0x10).value(), 0);
    EXPECT_TRUE(cpu.zero());
    run(cpu, 5);
    EXPECT_EQ(cpu.peek(0x10).value(), 0xff);
    EXPECT_TRUE(cpu.signFlag());
    run(cpu, 4);
    EXPECT_EQ(cpu.X(), 0xff);
    EXPECT_TRUE(cpu.signFlag());
    run(cpu, 2);
    EXPECT_EQ(cpu.X(), 0);
    EXPECT_TRUE(cpu.zero());
    run(cpu, 4);
    EXPECT_EQ(cpu.Y(), 0);
    EXPECT_TRUE(cpu.zero());
}

TEST_CASE("Zero-page indexed reads and writes wrap and retain their store address") {
    Cpu cpu;
    cpu.store(0x0001, 0x42);
    cpu.store(0x0101, 0x99);
    program(cpu, {0xa2, 2, 0xb5, 0xff, 0x95, 0xfe, 0xa0, 2, 0xb6, 0xff, 0x96, 0xfe});
    run(cpu, 10);
    EXPECT_EQ(cpu.A(), 0x42);
    EXPECT_EQ(cpu.peek(0).value(), 0x42);
    EXPECT_EQ(cpu.peek(0x100).value(), 0);
    run(cpu, 10);
    EXPECT_EQ(cpu.X(), 0x42);
    EXPECT_EQ(cpu.peek(0).value(), 0x42);
    EXPECT_TRUE(cpu.atInstructionBoundary());
}

TEST_CASE("Indexed-indirect wraps both pointer bytes and keeps the full 16-bit target") {
    Cpu cpu;
    cpu.store(0xff, 0x34);
    cpu.store(0, 0x05);
    cpu.store(0x100, 0x06); // Must not be the high pointer byte.
    cpu.store(0x0534, 0x42);
    cpu.store(0x0034, 0x99); // Must not truncate the target to a byte.
    program(cpu, {0xa2, 2, 0xa1, 0xfd, 0x81, 0xfd});
    run(cpu, 14);
    EXPECT_EQ(cpu.A(), 0x42);
    EXPECT_EQ(cpu.peek(0x0534).value(), 0x42);
    EXPECT_TRUE(cpu.atInstructionBoundary());
}

TEST_CASE("Indirect-indexed wraps pointer high byte then adds Y and page cost") {
    Cpu cpu;
    cpu.store(0xff, 0xff);
    cpu.store(0, 0x04);
    cpu.store(0x100, 0x06);
    cpu.store(0x0500, 0x42);
    program(cpu, {0xa0, 1, 0xb1, 0xff, 0x91, 0xff});
    run(cpu, 8); // LDY 2 + LDA 6 (crossing).
    EXPECT_EQ(cpu.A(), 0x42);
    EXPECT_EQ(cpu.PC(), 0x0204);
    EXPECT_TRUE(cpu.atInstructionBoundary());
    run(cpu, 6); // STA is fixed six, not seven.
    EXPECT_EQ(cpu.peek(0x0500).value(), 0x42);
    EXPECT_TRUE(cpu.atInstructionBoundary());
}

TEST_CASE("Absolute indexed read page costs differ from fixed store and RMW costs") {
    for (const uint8_t low : {uint8_t{0xfe}, uint8_t{0xff}}) {
        Cpu cpu;
        cpu.store(static_cast<uint16_t>(0x0401 + low), 0x42);
        program(cpu, {0xa2, 1, 0xbd, low, 0x04, 0x9d, low, 0x04, 0xfe, low, 0x04});
        run(cpu, low == 0xfe ? 6u : 7u);
        EXPECT_EQ(cpu.A(), 0x42);
        EXPECT_EQ(cpu.PC(), 0x0205);
        EXPECT_TRUE(cpu.atInstructionBoundary());
        run(cpu, 5);
        EXPECT_TRUE(cpu.atInstructionBoundary());
        run(cpu, 7);
        EXPECT_TRUE(cpu.atInstructionBoundary());
        EXPECT_EQ(cpu.peek(static_cast<uint16_t>(0x0401 + low)).value(), 0x43);
    }
}

TEST_CASE("JMP indirect uses NMOS same-page high byte and not pointer address") {
    Cpu cpu;
    cpu.store(0x12ff, 0x34);
    cpu.store(0x1200, 0x05);
    cpu.store(0x1300, 0x06);
    // $1200 mirrors $0200 in CPU RAM, so keep the program at $0400.
    program(cpu, {0x6c, 0xff, 0x12}, 0x0400);
    run(cpu, 5);
    EXPECT_EQ(cpu.PC(), 0x0534);
    EXPECT_TRUE(cpu.atInstructionBoundary());
}

TEST_CASE("All eight branches are 2 untaken 3 taken and 4 crossing cycles") {
    struct Branch { uint8_t opcode, mask; bool setToTake; };
    constexpr Branch branches[] = {
        {0x90, 1, false}, {0xb0, 1, true}, {0xf0, 2, true}, {0xd0, 2, false},
        {0x30, 0x80, true}, {0x10, 0x80, false}, {0x50, 0x40, false}, {0x70, 0x40, true},
    };
    for (const auto &b : branches) {
        for (const bool take : {false, true}) {
            for (const uint16_t start : {uint16_t{0x0200}, uint16_t{0x02fd}}) {
                Cpu cpu;
                cpu.status(take == b.setToTake ? b.mask : 0);
                program(cpu, {b.opcode, 1}, start);
                const unsigned cycles = !take ? 2u : (start == 0x02fd ? 4u : 3u);
                run(cpu, cycles - 1);
                EXPECT_TRUE(!cpu.atInstructionBoundary());
                run(cpu, 1);
                EXPECT_TRUE(cpu.atInstructionBoundary());
                EXPECT_EQ(cpu.PC(), start + (take ? 3 : 2));
            }
        }
    }
    Cpu cpu;
    program(cpu, {0xd0, 0xfe});
    run(cpu, 3);
    EXPECT_EQ(cpu.PC(), 0x0200); // $FE is -2 from PC after the instruction.
    EXPECT_TRUE(cpu.atInstructionBoundary());
    program(cpu, {0xd0, 0xfe}, 0x02fe);
    run(cpu, 4);
    EXPECT_EQ(cpu.PC(), 0x02fe); // Backward page crossing from $0300.
    EXPECT_TRUE(cpu.atInstructionBoundary());
}

TEST_CASE("Fetch operand PC indexed address and branch wrap at 16 bits") {
    Cpu cpu;
    UpperMemory memory;
    EXPECT_TRUE(cpu.connect(memory));
    program(cpu, {0xa9, 0x42}, 0xffff);
    run(cpu, 2);
    EXPECT_EQ(cpu.A(), 0x42);
    EXPECT_EQ(cpu.PC(), 1);
    cpu.store(0, 0x77);
    program(cpu, {0xa2, 1, 0xbd, 0xff, 0xff});
    run(cpu, 7);
    EXPECT_EQ(cpu.A(), 0x77);
    EXPECT_TRUE(cpu.atInstructionBoundary());
    program(cpu, {0xd0, 0xfe}, 0xffff);
    cpu.zero(false);
    run(cpu, 4);
    EXPECT_EQ(cpu.PC(), 0xffff);
}

TEST_CASE("PHA PLA PHP PLP use page one wrap SP and normalize stack status") {
    Cpu cpu;
    cpu.S(0);
    cpu.status(0x41);
    program(cpu, {0xa9, 0x80, 0x48, 0xa9, 0, 0x68, 0x08, 0x28});
    run(cpu, 5);
    EXPECT_EQ(cpu.S(), 0xff);
    EXPECT_EQ(cpu.peek(0x0100).value(), 0x80);
    EXPECT_EQ(cpu.peek(0).value(), 0);
    run(cpu, 6);
    EXPECT_EQ(cpu.A(), 0x80);
    EXPECT_TRUE(cpu.signFlag());
    EXPECT_TRUE(!cpu.zero());
    EXPECT_EQ(cpu.S(), 0);
    const auto beforePush = cpu.status();
    run(cpu, 3);
    EXPECT_EQ(cpu.peek(0x0100).value(), (beforePush | 0x30));
    EXPECT_EQ(cpu.status(), beforePush); // PHP must not latch B.
    run(cpu, 4);
    EXPECT_EQ(cpu.status(), ((beforePush | 0x20) & 0xef));
    EXPECT_EQ(cpu.S(), 0);
}

TEST_CASE("JSR RTS round trip stores high then low return address on real stack") {
    Cpu cpu;
    program(cpu, {0x20, 0x00, 0x04, 0xa9, 0x42});
    cpu.store(0x0400, 0x60);
    run(cpu, 6);
    EXPECT_EQ(cpu.PC(), 0x0400);
    EXPECT_EQ(cpu.S(), 0xfb);
    EXPECT_EQ(cpu.peek(0x01fd).value(), 0x02);
    EXPECT_EQ(cpu.peek(0x01fc).value(), 0x02);
    EXPECT_EQ(cpu.peek(0x00fd).value(), 0);
    run(cpu, 6);
    EXPECT_EQ(cpu.PC(), 0x0203);
    EXPECT_EQ(cpu.S(), 0xfd);
    run(cpu, 2);
    EXPECT_EQ(cpu.A(), 0x42);
}

TEST_CASE("JSR operand and RTS return increment wrap across FFFF") {
    Cpu cpu;
    UpperMemory memory;
    EXPECT_TRUE(cpu.connect(memory));
    program(cpu, {0x20, 0x00, 0x04}, 0xfffe);
    cpu.store(0x0400, 0x60);
    run(cpu, 6);
    EXPECT_EQ(cpu.PC(), 0x0400);
    EXPECT_EQ(cpu.peek(0x01fd).value(), 0);
    EXPECT_EQ(cpu.peek(0x01fc).value(), 0);
    run(cpu, 6);
    EXPECT_EQ(cpu.PC(), 1);
    cpu.pushBig(0xffff);
    program(cpu, {0x60});
    run(cpu, 6);
    EXPECT_EQ(cpu.PC(), 0);
    EXPECT_EQ(cpu.S(), 0xfd);
}

TEST_CASE("BRK RTI round trip stacks PC plus two and B U before setting I") {
    Cpu cpu;
    UpperMemory memory;
    EXPECT_TRUE(cpu.connect(memory));
    memory.bytes[0xfffe] = 0x00;
    memory.bytes[0xffff] = 0x04;
    cpu.store(0x0400, 0x40);
    cpu.status(0x49); // C D V, interrupts enabled.
    program(cpu, {0x00, 0xea, 0xa9, 0x42});
    run(cpu, 7);
    EXPECT_EQ(cpu.PC(), 0x0400);
    EXPECT_EQ(cpu.S(), 0xfa);
    EXPECT_EQ(cpu.peek(0x01fd).value(), 0x02);
    EXPECT_EQ(cpu.peek(0x01fc).value(), 0x02);
    EXPECT_EQ(cpu.peek(0x01fb).value(), 0x79);
    EXPECT_TRUE(cpu.disableInterupts());
    EXPECT_TRUE(!cpu.softwareInterupt());
    run(cpu, 6);
    EXPECT_EQ(cpu.PC(), 0x0202);
    EXPECT_EQ(cpu.status(), 0x69);
    EXPECT_EQ(cpu.S(), 0xfd);
    run(cpu, 2);
    EXPECT_EQ(cpu.A(), 0x42);
}

TEST_SUIT_END
