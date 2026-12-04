#include "instruction-mode.h"
#include "mls-unit-test/unittest.h"

#include <initializer_list>

namespace {
using namespace matnes::cpu;

// Independently transcribed from nesdev "CPU unofficial opcodes" / "Programming
// with unofficial opcodes" (opcode, operation, mode, cycles; negative = +1 on
// page cross). Not generated from instructionModes.
struct Entry {
    uint8_t opcode;
    Instruction instruction;
    MemoryMode mode;
    int cycles;
};
constexpr Entry unofficial[] = {
    {0x07, SLO, ZeroPage, 5}, {0x17, SLO, ZeroPageX, 6}, {0x0F, SLO, Absolute, 6}, {0x1F, SLO, AbsoluteX, 7},
    {0x1B, SLO, AbsoluteY, 7}, {0x03, SLO, _IndirectX_, 8}, {0x13, SLO, _Indirect_Y, 8},
    {0x27, RLA, ZeroPage, 5}, {0x37, RLA, ZeroPageX, 6}, {0x2F, RLA, Absolute, 6}, {0x3F, RLA, AbsoluteX, 7},
    {0x3B, RLA, AbsoluteY, 7}, {0x23, RLA, _IndirectX_, 8}, {0x33, RLA, _Indirect_Y, 8},
    {0x47, SRE, ZeroPage, 5}, {0x57, SRE, ZeroPageX, 6}, {0x4F, SRE, Absolute, 6}, {0x5F, SRE, AbsoluteX, 7},
    {0x5B, SRE, AbsoluteY, 7}, {0x43, SRE, _IndirectX_, 8}, {0x53, SRE, _Indirect_Y, 8},
    {0x67, RRA, ZeroPage, 5}, {0x77, RRA, ZeroPageX, 6}, {0x6F, RRA, Absolute, 6}, {0x7F, RRA, AbsoluteX, 7},
    {0x7B, RRA, AbsoluteY, 7}, {0x63, RRA, _IndirectX_, 8}, {0x73, RRA, _Indirect_Y, 8},
    {0xC7, DCP, ZeroPage, 5}, {0xD7, DCP, ZeroPageX, 6}, {0xCF, DCP, Absolute, 6}, {0xDF, DCP, AbsoluteX, 7},
    {0xDB, DCP, AbsoluteY, 7}, {0xC3, DCP, _IndirectX_, 8}, {0xD3, DCP, _Indirect_Y, 8},
    {0xE7, ISB, ZeroPage, 5}, {0xF7, ISB, ZeroPageX, 6}, {0xEF, ISB, Absolute, 6}, {0xFF, ISB, AbsoluteX, 7},
    {0xFB, ISB, AbsoluteY, 7}, {0xE3, ISB, _IndirectX_, 8}, {0xF3, ISB, _Indirect_Y, 8},
    {0x87, SAX, ZeroPage, 3}, {0x97, SAX, ZeroPageY, 4}, {0x8F, SAX, Absolute, 4}, {0x83, SAX, _IndirectX_, 6},
    {0xA7, LAX, ZeroPage, 3}, {0xB7, LAX, ZeroPageY, 4}, {0xAF, LAX, Absolute, 4}, {0xBF, LAX, AbsoluteY, -4},
    {0xA3, LAX, _IndirectX_, 6}, {0xB3, LAX, _Indirect_Y, -5},
    {0x0B, ANC, Immediate, 2}, {0x2B, ANC, Immediate, 2}, {0x4B, ALR, Immediate, 2}, {0x6B, ARR, Immediate, 2},
    {0xCB, SBX, Immediate, 2}, {0xEB, SBC, Immediate, 2}, {0x8B, ANE, Immediate, 2}, {0xAB, LXA, Immediate, 2},
    {0xBB, LAS, AbsoluteY, -4}, {0x9F, SHA, AbsoluteY, 5}, {0x93, SHA, _Indirect_Y, 6}, {0x9E, SHX, AbsoluteY, 5},
    {0x9C, SHY, AbsoluteX, 5}, {0x9B, TAS, AbsoluteY, 5},
    {0x1A, NOP, Implied, 2}, {0x3A, NOP, Implied, 2}, {0x5A, NOP, Implied, 2}, {0x7A, NOP, Implied, 2},
    {0xDA, NOP, Implied, 2}, {0xFA, NOP, Implied, 2},
    {0x80, NOP, Immediate, 2}, {0x82, NOP, Immediate, 2}, {0x89, NOP, Immediate, 2}, {0xC2, NOP, Immediate, 2},
    {0xE2, NOP, Immediate, 2},
    {0x04, NOP, ZeroPage, 3}, {0x44, NOP, ZeroPage, 3}, {0x64, NOP, ZeroPage, 3},
    {0x14, NOP, ZeroPageX, 4}, {0x34, NOP, ZeroPageX, 4}, {0x54, NOP, ZeroPageX, 4}, {0x74, NOP, ZeroPageX, 4},
    {0xD4, NOP, ZeroPageX, 4}, {0xF4, NOP, ZeroPageX, 4},
    {0x0C, NOP, Absolute, 4},
    {0x1C, NOP, AbsoluteX, -4}, {0x3C, NOP, AbsoluteX, -4}, {0x5C, NOP, AbsoluteX, -4}, {0x7C, NOP, AbsoluteX, -4},
    {0xDC, NOP, AbsoluteX, -4}, {0xFC, NOP, AbsoluteX, -4},
};
static_assert(std::size(unofficial) == 93);
constexpr uint8_t jams[] = {0x02, 0x12, 0x22, 0x32, 0x42, 0x52, 0x62, 0x72, 0x92, 0xB2, 0xD2, 0xF2};

constexpr bool tableMatches() {
    for (const auto &entry : unofficial) {
        const auto &info = instructionModes[entry.opcode];
        if (info.instruction != entry.instruction || info.mode != entry.mode || info.official) return false;
        if (info.executionTime != (entry.cycles < 0 ? -entry.cycles : entry.cycles)) return false;
        if ((info.conditionalCycles == ConditionalCycles::PageCross) != (entry.cycles < 0)) return false;
    }
    for (const auto code : jams) {
        if (instructionModes[code].instruction != Illegal) return false;
    }
    return true;
}
static_assert(tableMatches());
// The assembler keeps to official encodings only.
static_assert(getInstructionEnum("LAX") == Illegal);
static_assert(getInfoFromInstructionAndMode(NOP, ZeroPage).instruction == Illegal);

struct Run {
    Cpu cpu;
    unsigned cycles = 0;
};
// Executes one instruction placed at $0200 and counts its cycles.
void execute(Run &r, std::initializer_list<uint8_t> bytes) {
    uint16_t address = 0x0200;
    for (const auto byte : bytes) r.cpu.store(address++, byte);
    r.cpu.PC(0x0200);
    r.cycles = 0;
    do {
        r.cpu.tick();
        ++r.cycles;
    } while (!r.cpu.atInstructionBoundary() && r.cycles < 20);
}
} // namespace

TEST_SUIT_BEGIN(Unofficial)

TEST_CASE("Read-modify-write combinations write memory and combine with A") {
    Run r;
    r.cpu.store(0x10, 0x81);
    r.cpu.A(0x01);
    r.cpu.carry(false);
    execute(r, {0x07, 0x10}); // SLO $10
    EXPECT_EQ(r.cpu.ramBig(0x10), 0x02);
    EXPECT_EQ(r.cpu.A(), 0x03);
    EXPECT_TRUE(r.cpu.carry());
    EXPECT_EQ(r.cycles, 5u);

    r.cpu.store(0x10, 0x81);
    r.cpu.A(0xff);
    r.cpu.carry(true);
    execute(r, {0x27, 0x10}); // RLA $10
    EXPECT_EQ(r.cpu.ramBig(0x10), 0x03);
    EXPECT_EQ(r.cpu.A(), 0x03);
    EXPECT_TRUE(r.cpu.carry());

    r.cpu.store(0x10, 0x03);
    r.cpu.A(0x01);
    execute(r, {0x47, 0x10}); // SRE $10
    EXPECT_EQ(r.cpu.ramBig(0x10), 0x01);
    EXPECT_EQ(r.cpu.A(), 0x00);
    EXPECT_TRUE(r.cpu.carry() && r.cpu.zero());

    r.cpu.store(0x10, 0x02);
    r.cpu.A(0x01);
    r.cpu.carry(true);
    execute(r, {0x67, 0x10}); // RRA $10: memory $81, then A = 1 + $81 + 0.
    EXPECT_EQ(r.cpu.ramBig(0x10), 0x81);
    EXPECT_EQ(r.cpu.A(), 0x82);
    EXPECT_TRUE(!r.cpu.carry());

    r.cpu.store(0x10, 0x01);
    r.cpu.A(0x00);
    execute(r, {0xc7, 0x10}); // DCP $10
    EXPECT_EQ(r.cpu.ramBig(0x10), 0x00);
    EXPECT_TRUE(r.cpu.zero() && r.cpu.carry());

    r.cpu.store(0x10, 0xff);
    r.cpu.A(0x05);
    r.cpu.carry(true);
    execute(r, {0xe7, 0x10}); // ISB $10: memory 0, A = 5 - 0.
    EXPECT_EQ(r.cpu.ramBig(0x10), 0x00);
    EXPECT_EQ(r.cpu.A(), 0x05);
    EXPECT_TRUE(r.cpu.carry());
}

TEST_CASE("Indexed RMW always takes the long form: SLO (zp),Y is 8 cycles") {
    Run r;
    r.cpu.store(0x20, 0xff);
    r.cpu.store(0x21, 0x02);
    r.cpu.store(0x0300, 0x40);
    r.cpu.Y(1);
    r.cpu.A(0);
    execute(r, {0x13, 0x20}); // SLO ($20),Y -> $0300 across a page.
    EXPECT_EQ(r.cpu.ramBig(0x0300), 0x80);
    EXPECT_EQ(r.cpu.A(), 0x80);
    EXPECT_EQ(r.cycles, 8u);
}

TEST_CASE("SAX, LAX and LAS move register combinations") {
    Run r;
    r.cpu.A(0xf0);
    r.cpu.X(0x3c);
    execute(r, {0x87, 0x30}); // SAX $30
    EXPECT_EQ(r.cpu.ramBig(0x30), 0x30);
    r.cpu.store(0x0400, 0x85);
    r.cpu.Y(0x10);
    execute(r, {0xbf, 0xf0, 0x03}); // LAX $03F0,Y -> $0400 (page cross).
    EXPECT_EQ(r.cpu.A(), 0x85);
    EXPECT_EQ(r.cpu.X(), 0x85);
    EXPECT_TRUE(r.cpu.signFlag());
    EXPECT_EQ(r.cycles, 5u);
    r.cpu.store(0x0410, 0xf0);
    r.cpu.S(0xfd);
    execute(r, {0xbb, 0x00, 0x04}); // LAS $0400,Y
    EXPECT_EQ(r.cpu.A(), 0xf0);
    EXPECT_EQ(r.cpu.X(), 0xf0);
    EXPECT_EQ(r.cpu.S(), 0xf0);
    EXPECT_EQ(r.cycles, 4u);
}

TEST_CASE("Immediate combinations ANC ALR ARR SBX and SBC #$EB") {
    Run r;
    r.cpu.A(0xff);
    r.cpu.carry(false);
    execute(r, {0x0b, 0x80}); // ANC
    EXPECT_EQ(r.cpu.A(), 0x80);
    EXPECT_TRUE(r.cpu.carry() && r.cpu.signFlag());
    r.cpu.A(0xff);
    execute(r, {0x4b, 0x03}); // ALR
    EXPECT_EQ(r.cpu.A(), 0x01);
    EXPECT_TRUE(r.cpu.carry());
    r.cpu.A(0xc0);
    r.cpu.carry(true);
    execute(r, {0x6b, 0xff}); // ARR: ($C0 >> 1) | $80 = $E0; C = bit 6, V = bit 6 ^ bit 5.
    EXPECT_EQ(r.cpu.A(), 0xe0);
    EXPECT_TRUE(r.cpu.carry());
    EXPECT_TRUE(!r.cpu.overflowFlag());
    r.cpu.A(0x0f);
    r.cpu.X(0x0e);
    execute(r, {0xcb, 0x05}); // SBX: X = ($0F & $0E) - 5.
    EXPECT_EQ(r.cpu.X(), 0x09);
    EXPECT_TRUE(r.cpu.carry());
    r.cpu.A(0x10);
    r.cpu.carry(true);
    execute(r, {0xeb, 0x01}); // SBC #$01 alias.
    EXPECT_EQ(r.cpu.A(), 0x0f);
}

TEST_CASE("Unofficial NOPs read their operand and take the documented cycles") {
    Run r;
    execute(r, {0x1a});
    EXPECT_EQ(r.cycles, 2u);
    execute(r, {0x80, 0x55});
    EXPECT_EQ(r.cycles, 2u);
    EXPECT_EQ(r.cpu.PC(), 0x0202);
    execute(r, {0x04, 0x10});
    EXPECT_EQ(r.cycles, 3u);
    execute(r, {0x14, 0x10});
    EXPECT_EQ(r.cycles, 4u);
    r.cpu.X(0x20);
    execute(r, {0x1c, 0xf0, 0x02}); // NOP $02F0,X crosses into $0310.
    EXPECT_EQ(r.cycles, 5u);
    EXPECT_EQ(r.cpu.PC(), 0x0203);
}

TEST_CASE("SHY, SHX, SHA and TAS store register AND (high byte + 1)") {
    Run r;
    r.cpu.Y(0xff);
    r.cpu.X(0x10);
    execute(r, {0x9c, 0x00, 0x12}); // SHY $1200,X -> $1210 gets $FF & $13.
    EXPECT_EQ(r.cpu.ramBig(0x1210), 0x13);
    EXPECT_EQ(r.cycles, 5u);
    r.cpu.X(0xff);
    r.cpu.Y(0x01);
    execute(r, {0x9e, 0x00, 0x05}); // SHX $0500,Y -> $0501 gets $FF & $06.
    EXPECT_EQ(r.cpu.ramBig(0x0501), 0x06);
    r.cpu.A(0xff);
    r.cpu.X(0xf7);
    execute(r, {0x9f, 0x00, 0x05}); // SHA $0500,Y -> $0501 gets $FF & $F7 & $06.
    EXPECT_EQ(r.cpu.ramBig(0x0501), 0x06);
    r.cpu.A(0x3f);
    r.cpu.X(0xf3);
    execute(r, {0x9b, 0x00, 0x07}); // TAS $0700,Y: S = $33, stores $33 & $08.
    EXPECT_EQ(r.cpu.S(), 0x33);
    EXPECT_EQ(r.cpu.ramBig(0x0701), 0x00);
}

TEST_SUIT_END
