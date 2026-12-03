#include "cpu.h"
#include "mls-unit-test/unittest.h"
#include "official_opcodes.h"

#include <initializer_list>
#include <vector>

namespace {
using namespace matnes::cpu;
struct Event {
    bool write;
    uint16_t address;
    uint8_t value;
    bool operator==(const Event &) const = default;
};
constexpr Event R(uint16_t address, uint8_t value = 0) { return {false, address, value}; }
constexpr Event W(uint16_t address, uint8_t value) { return {true, address, value}; }
class Memory : public matnes::IBusComponent {
public:
    std::vector<uint8_t> bytes = std::vector<uint8_t>(65536);
    unsigned ioReads = 0;
    Cpu *raiseIrqOnIoWrite = nullptr;
    bool write(uint16_t a, uint8_t v) override {
        bytes[a] = v;
        if (a == 0x2000 && raiseIrqOnIoWrite) raiseIrqOnIoWrite->setIrqLine(true);
        return true;
    }
    std::optional<uint8_t> read(uint16_t a) override {
        if (a == 0x2000) ++ioReads;
        return bytes[a];
    }
    std::optional<uint8_t> peek(uint16_t a) const override { return bytes[a]; }
};
class Log : public matnes::IBusObserver {
public:
    std::vector<Event> events;
    void onRead(uint16_t a, uint8_t v) override { events.push_back(R(a, v)); }
    void onWrite(uint16_t a, uint8_t v) override { events.push_back(W(a, v)); }
};
struct Rig {
    Cpu cpu;
    Memory memory;
    Log log;
    Rig() { cpu.connect(memory); cpu.observeBus(&log); }
    void program(std::initializer_list<uint8_t> bytes, uint16_t pc = 0x0200) {
        uint16_t address = pc;
        for (auto byte : bytes) {
            cpu.store(address, byte);
            address = wrapAddress(int{address} + 1);
        }
        cpu.PC(pc);
        log.events.clear();
    }
    void ticks(unsigned count) {
        for (unsigned i = 0; i < count; ++i) {
            const auto before = log.events.size();
            cpu.tick();
            EXPECT_EQ(log.events.size(), before + 1);
        }
    }
    void expect(std::initializer_list<Event> expected) const {
        EXPECT_EQ(log.events.size(), expected.size());
        std::size_t i = 0;
        for (const auto &event : expected) {
            EXPECT_EQ(log.events[i].write, event.write);
            EXPECT_EQ(log.events[i].address, event.address);
            EXPECT_EQ(log.events[i].value, event.value);
            ++i;
        }
    }
};
}

TEST_SUIT_BEGIN(CpuBus)

TEST_CASE("Every official opcode performs exactly one bus transaction per tick") {
    for (const auto &reference : opcode_reference::official) {
        Rig rig;
        rig.cpu.store(0x10, 0);
        rig.cpu.store(0x11, 4);
        rig.cpu.store(0x12, 4);
        rig.cpu.X(1);
        rig.cpu.Y(1);
        rig.program({reference.opcode, 0x10, 0x04});
        unsigned cycles = 0;
        do {
            rig.ticks(1);
            ++cycles;
        } while (!rig.cpu.atInstructionBoundary() && cycles < 8);
        EXPECT_TRUE(rig.cpu.atInstructionBoundary());
        const bool taken = reference.opcode == 0x90 || reference.opcode == 0xd0 ||
                           reference.opcode == 0x10 || reference.opcode == 0x50;
        EXPECT_EQ(cycles, unsigned{reference.cycles} + (taken ? 1u : 0u));
    }
}

TEST_CASE("Debugger peek and prefetch trace never appear in the physical bus log") {
    Rig rig;
    rig.program({0xa9, 0x42});
    EXPECT_EQ(rig.cpu.peek(0x0200).value(), 0xa9);
    EXPECT_EQ(rig.cpu.instructionTrace()->opcode.value(), 0xa9);
    EXPECT_TRUE(rig.log.events.empty());
    rig.ticks(1);
    EXPECT_TRUE(!rig.cpu.instructionTrace());
    EXPECT_EQ(rig.log.events.size(), 1u);
    EXPECT_EQ(rig.cpu.A(), 0); // Fetch alone must not execute LDA.
}

TEST_CASE("STA absolute only writes its IO destination on cycle four") {
    Rig rig;
    rig.cpu.A(0x42);
    rig.program({0x8d, 0x00, 0x20});
    rig.ticks(3);
    EXPECT_EQ(rig.memory.bytes[0x2000], 0);
    EXPECT_EQ(rig.memory.ioReads, 0u);
    rig.ticks(1);
    EXPECT_EQ(rig.memory.bytes[0x2000], 0x42);
    EXPECT_EQ(rig.memory.ioReads, 0u);
    rig.expect({R(0x0200, 0x8d), R(0x0201), R(0x0202, 0x20), W(0x2000, 0x42)});
}

TEST_CASE("Absolute RMW reads then writes old then new on separate cycles") {
    Rig rig;
    rig.memory.bytes[0x2000] = 0x7f;
    rig.program({0xee, 0x00, 0x20});
    rig.ticks(4);
    EXPECT_EQ(rig.memory.bytes[0x2000], 0x7f);
    rig.ticks(1);
    EXPECT_EQ(rig.memory.bytes[0x2000], 0x7f);
    rig.ticks(1);
    EXPECT_EQ(rig.memory.bytes[0x2000], 0x80);
    EXPECT_EQ(rig.memory.ioReads, 1u);
    rig.expect({R(0x0200, 0xee), R(0x0201), R(0x0202, 0x20),
                R(0x2000, 0x7f), W(0x2000, 0x7f), W(0x2000, 0x80)});
}

TEST_CASE("Absolute indexed reads use provisional page only when crossing") {
    Rig rig;
    rig.cpu.X(1);
    rig.cpu.store(0x0400, 0x11);
    rig.cpu.store(0x0500, 0x42);
    rig.program({0xbd, 0xff, 0x04});
    rig.ticks(4);
    EXPECT_EQ(rig.cpu.A(), 0);
    rig.ticks(1);
    EXPECT_EQ(rig.cpu.A(), 0x42);
    rig.expect({R(0x0200, 0xbd), R(0x0201, 0xff), R(0x0202, 4), R(0x0400, 0x11), R(0x0500, 0x42)});
    rig.program({0xbd, 0xfe, 0x04});
    rig.ticks(4);
    rig.expect({R(0x0200, 0xbd), R(0x0201, 0xfe), R(0x0202, 4), R(0x04ff)});
}

TEST_CASE("Indexed stores always dummy-read provisional address then write") {
    for (const uint8_t low : {uint8_t{0xfe}, uint8_t{0xff}}) {
        Rig rig;
        rig.cpu.X(1);
        rig.cpu.A(0x42);
        rig.program({0x9d, low, 0x04});
        rig.ticks(5);
        const auto provisional = static_cast<uint16_t>(low == 0xfe ? 0x04ff : 0x0400);
        const auto target = static_cast<uint16_t>(low == 0xfe ? 0x04ff : 0x0500);
        rig.expect({R(0x0200, 0x9d), R(0x0201, low), R(0x0202, 4), R(provisional), W(target, 0x42)});
    }
}

TEST_CASE("Indexed RMW always has dummy read read old write and new write") {
    Rig rig;
    rig.cpu.X(1);
    rig.cpu.store(0x0500, 0x42);
    rig.program({0xfe, 0xff, 0x04});
    rig.ticks(7);
    rig.expect({R(0x0200, 0xfe), R(0x0201, 0xff), R(0x0202, 4), R(0x0400),
                R(0x0500, 0x42), W(0x0500, 0x42), W(0x0500, 0x43)});
}

TEST_CASE("Zero page indexing and indexed-indirect have correct dummy reads and wrap") {
    Rig rig;
    rig.cpu.X(2);
    rig.cpu.store(0xff, 0x34);
    rig.cpu.store(0, 5);
    rig.cpu.store(0x0534, 0x42);
    rig.program({0xa1, 0xfd});
    rig.ticks(6);
    rig.expect({R(0x0200, 0xa1), R(0x0201, 0xfd), R(0xfd), R(0xff, 0x34), R(0, 5), R(0x0534, 0x42)});
    rig.program({0xb5, 0xff});
    rig.ticks(4);
    rig.expect({R(0x0200, 0xb5), R(0x0201, 0xff), R(0xff, 0x34), R(1)});
}

TEST_CASE("Indirect indexed wraps pointer then dummy-reads uncorrected high page") {
    Rig rig;
    rig.cpu.Y(1);
    rig.cpu.store(0xff, 0xff);
    rig.cpu.store(0, 4);
    rig.cpu.store(0x0500, 0x42);
    rig.program({0xb1, 0xff});
    rig.ticks(6);
    rig.expect({R(0x0200, 0xb1), R(0x0201, 0xff), R(0xff, 0xff), R(0, 4), R(0x0400), R(0x0500, 0x42)});
}

TEST_CASE("Branches read sequential PC then provisional target page only if taken") {
    Rig rig;
    rig.program({0xd0, 0x01}, 0x02fd);
    rig.ticks(4);
    rig.expect({R(0x02fd, 0xd0), R(0x02fe, 1), R(0x02ff), R(0x0200)});
    EXPECT_EQ(rig.cpu.PC(), 0x0300);
    rig.program({0xd0, 0xfe}, 0x02fe);
    rig.ticks(4);
    rig.expect({R(0x02fe, 0xd0), R(0x02ff, 0xfe), R(0x0300), R(0x03fe)});
    EXPECT_EQ(rig.cpu.PC(), 0x02fe);
    rig.cpu.zero(true);
    rig.program({0xd0, 1});
    rig.ticks(2);
    rig.expect({R(0x0200, 0xd0), R(0x0201, 1)});
}

TEST_CASE("JSR and RTS fetch and stack traffic match all twelve cycles") {
    Rig rig;
    rig.cpu.store(0x0400, 0x60);
    rig.program({0x20, 0x00, 0x04});
    rig.ticks(6);
    rig.expect({R(0x0200, 0x20), R(0x0201), R(0x01fd), W(0x01fd, 2), W(0x01fc, 2), R(0x0202, 4)});
    rig.log.events.clear();
    rig.ticks(6);
    rig.expect({R(0x0400, 0x60), R(0x0401), R(0x01fb), R(0x01fc, 2), R(0x01fd, 2), R(0x0202, 4)});
    EXPECT_EQ(rig.cpu.PC(), 0x0203);
}

TEST_CASE("Cold and warm reset use seven reads and never write stack memory") {
    Rig rig;
    rig.memory.bytes[0xfffc] = 0x23;
    rig.memory.bytes[0xfffd] = 0xc1;
    rig.cpu.start();
    rig.expect({R(0), R(0), R(0x0100), R(0x01ff), R(0x01fe), R(0xfffc, 0x23), R(0xfffd, 0xc1)});
    EXPECT_EQ(rig.cpu.cycles(), 7u);
    EXPECT_EQ(rig.cpu.PC(), 0xc123);
    EXPECT_EQ(rig.cpu.instructionTrace()->cycle, 7u);
    EXPECT_EQ(rig.cpu.S(), 0xfd);
    EXPECT_TRUE(rig.cpu.disableInterupts());
    rig.cpu.S(0x80);
    rig.cpu.A(0x42);
    rig.cpu.store(0x0180, 0x99);
    rig.cpu.PC(0x0200);
    rig.log.events.clear();
    rig.cpu.requestReset();
    EXPECT_TRUE(!rig.cpu.instructionTrace());
    rig.ticks(7);
    rig.expect({R(0x0200), R(0x0200), R(0x0180, 0x99), R(0x017f), R(0x017e), R(0xfffc, 0x23), R(0xfffd, 0xc1)});
    EXPECT_EQ(rig.cpu.S(), 0x7d);
    EXPECT_EQ(rig.cpu.A(), 0x42);
    EXPECT_EQ(rig.cpu.peek(0x0180).value(), 0x99);
}

TEST_CASE("IRQ waits for the entire STA and pushes B zero before taking FFFE vector") {
    Rig rig;
    rig.cpu.A(0x42);
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 0x40;
    rig.program({0x8d, 0, 0x20, 0xea});
    rig.ticks(2);
    rig.cpu.setIrqLine(true);
    rig.ticks(2);
    EXPECT_EQ(rig.memory.bytes[0x2000], 0x42);
    EXPECT_EQ(rig.cpu.S(), 0xfd);
    EXPECT_TRUE(!rig.cpu.instructionTrace());
    rig.log.events.clear();
    rig.ticks(7);
    rig.expect({R(0x0203, 0xea), R(0x0203, 0xea), W(0x01fd, 2), W(0x01fc, 3),
                W(0x01fb, 0x20), R(0xfffe), R(0xffff, 0x40)});
    EXPECT_EQ(rig.cpu.PC(), 0x4000);
    EXPECT_TRUE(rig.cpu.disableInterupts());
}

TEST_CASE("BRK padding status vector and RTI each occupy their actual bus cycles") {
    Rig rig;
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 4;
    rig.cpu.store(0x0400, 0x40);
    rig.program({0, 0xea});
    rig.ticks(7);
    rig.expect({R(0x0200), R(0x0201, 0xea), W(0x01fd, 2), W(0x01fc, 2), W(0x01fb, 0x30), R(0xfffe), R(0xffff, 4)});
    rig.log.events.clear();
    rig.ticks(6);
    rig.expect({R(0x0400, 0x40), R(0x0401), R(0x01fa), R(0x01fb, 0x30), R(0x01fc, 2), R(0x01fd, 2)});
    EXPECT_EQ(rig.cpu.PC(), 0x0202);
    EXPECT_EQ(rig.cpu.status(), 0x20);
}

TEST_CASE("NMI is edge latched survives line falling and has priority over level IRQ") {
    Rig rig;
    rig.memory.bytes[0xfffa] = 0;
    rig.memory.bytes[0xfffb] = 4;
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 5;
    rig.cpu.store(0x0400, 0x40); // RTI
    rig.program({0xea, 0xea});
    rig.ticks(1);
    rig.cpu.setIrqLine(true);
    rig.cpu.setNmiLine(true);
    rig.cpu.setNmiLine(false); // The pending edge must survive.
    rig.ticks(1);
    EXPECT_EQ(rig.cpu.S(), 0xfd);
    rig.log.events.clear();
    rig.ticks(7);
    rig.expect({R(0x0201, 0xea), R(0x0201, 0xea), W(0x01fd, 2), W(0x01fc, 1),
                W(0x01fb, 0x20), R(0xfffa), R(0xfffb, 4)});
    EXPECT_EQ(rig.cpu.PC(), 0x0400);
    rig.ticks(6); // RTI restores I=0; IRQ is still asserted.
    rig.ticks(7);
    EXPECT_EQ(rig.cpu.PC(), 0x0500);
}

TEST_CASE("Held NMI does not retrigger but another rising edge does despite I") {
    Rig rig;
    rig.memory.bytes[0xfffa] = 0;
    rig.memory.bytes[0xfffb] = 4;
    rig.cpu.store(0x0400, 0xea);
    rig.cpu.store(0x0401, 0xea);
    rig.program({0xea});
    rig.cpu.setNmiLine(true);
    rig.ticks(9); // NOP polls the edge, followed by seven entry cycles.
    rig.cpu.setNmiLine(true);
    rig.ticks(2);
    EXPECT_EQ(rig.cpu.PC(), 0x0401);
    rig.cpu.setNmiLine(false);
    rig.cpu.setNmiLine(true);
    rig.ticks(9); // Poll during the next NOP, then enter despite I=1.
    EXPECT_EQ(rig.cpu.PC(), 0x0400);
    EXPECT_EQ(rig.cpu.S(), 0xf7);
}

TEST_CASE("IRQ is masked by I and CLI takes effect after the following instruction") {
    Rig rig;
    rig.cpu.disableInterupts(true);
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 4;
    rig.program({0x58, 0xea, 0xea});
    rig.cpu.setIrqLine(true);
    rig.ticks(2);
    EXPECT_EQ(rig.cpu.PC(), 0x0201);
    EXPECT_TRUE(rig.cpu.atInstructionBoundary());
    rig.ticks(2);
    EXPECT_EQ(rig.cpu.PC(), 0x0202);
    EXPECT_EQ(rig.cpu.S(), 0xfd);
    EXPECT_TRUE(!rig.cpu.atInstructionBoundary());
    rig.ticks(7);
    EXPECT_EQ(rig.cpu.PC(), 0x0400);
    EXPECT_EQ(rig.cpu.peek(0x01fc).value(), 2);
}

TEST_CASE("SEI polls old I while PLP delays clearing I by one instruction") {
    Rig sei;
    sei.memory.bytes[0xfffe] = 0;
    sei.memory.bytes[0xffff] = 4;
    sei.program({0x78, 0xea});
    sei.ticks(1);
    sei.cpu.setIrqLine(true); // Arrives after fetch, before SEI sets I.
    sei.ticks(1);
    EXPECT_TRUE(sei.cpu.disableInterupts());
    sei.ticks(7);
    EXPECT_EQ(sei.cpu.PC(), 0x0400);
    EXPECT_EQ(sei.cpu.peek(0x01fb).value(), 0x24);

    Rig plp;
    plp.cpu.disableInterupts(true);
    plp.cpu.push(0x20);
    plp.memory.bytes[0xfffe] = 0;
    plp.memory.bytes[0xffff] = 4;
    plp.program({0x28, 0xea, 0xea});
    plp.cpu.setIrqLine(true);
    plp.ticks(4);
    EXPECT_TRUE(!plp.cpu.disableInterupts());
    EXPECT_EQ(plp.cpu.PC(), 0x0201);
    plp.ticks(2);
    EXPECT_EQ(plp.cpu.PC(), 0x0202);
    plp.ticks(7);
    EXPECT_EQ(plp.cpu.PC(), 0x0400);
}

TEST_CASE("NMI can hijack BRK vector while preserving its B one stack annotation") {
    Rig rig;
    rig.memory.bytes[0xfffa] = 0;
    rig.memory.bytes[0xfffb] = 5;
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 4;
    rig.program({0, 0xea});
    rig.ticks(4);
    rig.cpu.setNmiLine(true);
    rig.ticks(1);
    EXPECT_TRUE(!rig.cpu.disableInterupts()); // I changes on vector-low read.
    rig.ticks(1);
    EXPECT_TRUE(rig.cpu.disableInterupts());
    rig.ticks(1);
    EXPECT_EQ(rig.cpu.PC(), 0x0500);
    EXPECT_EQ(rig.cpu.peek(0x01fb).value(), 0x30);
    EXPECT_EQ(rig.log.events[5].address, 0xfffa);
    EXPECT_EQ(rig.log.events[6].address, 0xfffb);
}

TEST_CASE("Late NMI cannot hijack and at least one handler instruction executes") {
    Rig rig;
    rig.memory.bytes[0xfffa] = 0;
    rig.memory.bytes[0xfffb] = 5;
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 4;
    rig.cpu.store(0x0400, 0xea);
    rig.program({0, 0xea});
    rig.ticks(5);
    rig.cpu.setNmiLine(true); // Vector selection was already latched.
    rig.ticks(2);
    EXPECT_EQ(rig.cpu.PC(), 0x0400);
    EXPECT_TRUE(rig.cpu.instructionTrace().has_value());
    rig.ticks(2);
    EXPECT_EQ(rig.cpu.PC(), 0x0401);
    rig.ticks(7);
    EXPECT_EQ(rig.cpu.PC(), 0x0500);
}

TEST_CASE("NMI hijacks hardware IRQ vector but keeps B zero") {
    Rig rig;
    rig.memory.bytes[0xfffa] = 0;
    rig.memory.bytes[0xfffb] = 5;
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 4;
    rig.program({0xea});
    rig.ticks(1);
    rig.cpu.setIrqLine(true);
    rig.ticks(1);
    rig.ticks(4);
    rig.cpu.setNmiLine(true);
    rig.ticks(3);
    EXPECT_EQ(rig.cpu.PC(), 0x0500);
    EXPECT_EQ(rig.cpu.peek(0x01fb).value(), 0x20);
}

TEST_CASE("Taken branches poll at operand and crossing fixup but not the middle cycle") {
    for (const bool cross : {false, true}) {
        Rig rig;
        rig.memory.bytes[0xfffe] = 0;
        rig.memory.bytes[0xffff] = 4;
        const uint16_t start = cross ? 0x02fd : 0x0200;
        const uint16_t target = cross ? 0x0300 : 0x0203;
        rig.cpu.store(target, 0xea);
        rig.program({0xd0, 1}, start);
        rig.ticks(2);
        rig.cpu.setIrqLine(true);
        rig.ticks(cross ? 2u : 1u);
        EXPECT_EQ(rig.cpu.PC(), target);
        if (!cross) {
            EXPECT_TRUE(rig.cpu.instructionTrace().has_value());
            rig.ticks(2); // No poll in branch cycle 3: execute the next NOP.
            EXPECT_EQ(rig.cpu.PC(), target + 1);
        }
        rig.ticks(7);
        EXPECT_EQ(rig.cpu.PC(), 0x0400);
    }
}

TEST_CASE("IO callback during final cycle cannot retroactively change that cycles poll") {
    Rig rig;
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 4;
    rig.memory.raiseIrqOnIoWrite = &rig.cpu;
    rig.program({0x8d, 0, 0x20, 0xea});
    rig.ticks(4);
    EXPECT_TRUE(rig.cpu.instructionTrace().has_value());
    rig.ticks(2);
    EXPECT_EQ(rig.cpu.PC(), 0x0204);
    EXPECT_TRUE(!rig.cpu.instructionTrace());
    rig.ticks(7);
    EXPECT_EQ(rig.cpu.PC(), 0x0400);
}

TEST_CASE("A polled IRQ stays accepted even if its external level then falls") {
    Rig rig;
    rig.memory.bytes[0xfffe] = 0;
    rig.memory.bytes[0xffff] = 4;
    rig.program({0xea});
    rig.ticks(1);
    rig.cpu.setIrqLine(true);
    rig.ticks(1);
    rig.cpu.setIrqLine(false);
    rig.ticks(7);
    EXPECT_EQ(rig.cpu.PC(), 0x0400);
}

TEST_CASE("Withdrawing level IRQ before the boundary cancels it unlike latched NMI") {
    Rig rig;
    rig.program({0xea, 0xea});
    rig.ticks(1);
    rig.cpu.setIrqLine(true);
    rig.cpu.setIrqLine(false);
    rig.ticks(3);
    EXPECT_EQ(rig.cpu.PC(), 0x0202);
    EXPECT_EQ(rig.cpu.S(), 0xfd);
}

TEST_SUIT_END
