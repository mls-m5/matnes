#include "assembler.h"
#include "instruction-mode.h"
#include "mls-unit-test/unittest.h"

#include <iostream>
#include <sstream>
#include <vector>

namespace {
using namespace matnes::cpu;
static_assert(getInstructionEnum("LDA") == LDA);
static_assert(getInstructionEnum("XYZ") == Illegal);
static_assert(getInstructionEnum("LDAX") == Illegal);
static_assert(getInstructionEnum("") == Illegal);
static_assert(getInstructionEnum(static_cast<const char *>(nullptr)) == Illegal);
static_assert(getInfoFromInstructionAndMode(STA, Immediate).instruction == Illegal);
static_assert(getInfoFromInstructionAndMode(Illegal, Implied).instruction == Illegal);

struct Example { const char *source; std::vector<uint8_t> bytes; };
// Independent literal examples from the official 6502 instruction reference.
// Expected bytes are NOT generated from instructionModes or assembler helpers.
const Example official[] = {
    {"ADC #$12", {0x69, 0x12}}, {"ADC $12", {0x65, 0x12}},
    {"ADC $12,X", {0x75, 0x12}}, {"ADC $1234", {0x6d, 0x34, 0x12}},
    {"ADC $1234,X", {0x7d, 0x34, 0x12}}, {"ADC $1234,Y", {0x79, 0x34, 0x12}},
    {"ADC ($12,X)", {0x61, 0x12}}, {"ADC ($12),Y", {0x71, 0x12}},
    {"AND #$12", {0x29, 0x12}}, {"AND $12", {0x25, 0x12}},
    {"AND $12,X", {0x35, 0x12}}, {"AND $1234", {0x2d, 0x34, 0x12}},
    {"AND $1234,X", {0x3d, 0x34, 0x12}}, {"AND $1234,Y", {0x39, 0x34, 0x12}},
    {"AND ($12,X)", {0x21, 0x12}}, {"AND ($12),Y", {0x31, 0x12}},
    {"ASL A", {0x0a}}, {"ASL $12", {0x06, 0x12}}, {"ASL $12,X", {0x16, 0x12}},
    {"ASL $1234", {0x0e, 0x34, 0x12}}, {"ASL $1234,X", {0x1e, 0x34, 0x12}},
    {"BCC $FE", {0x90, 0xfe}}, {"BCS $FE", {0xb0, 0xfe}}, {"BEQ $FE", {0xf0, 0xfe}},
    {"BIT $12", {0x24, 0x12}}, {"BIT $1234", {0x2c, 0x34, 0x12}},
    {"BMI $FE", {0x30, 0xfe}}, {"BNE $FE", {0xd0, 0xfe}}, {"BPL $FE", {0x10, 0xfe}},
    {"BRK", {0x00}}, {"BVC $FE", {0x50, 0xfe}}, {"BVS $FE", {0x70, 0xfe}},
    {"CLC", {0x18}}, {"CLD", {0xd8}}, {"CLI", {0x58}}, {"CLV", {0xb8}},
    {"CMP #$12", {0xc9, 0x12}}, {"CMP $12", {0xc5, 0x12}},
    {"CMP $12,X", {0xd5, 0x12}}, {"CMP $1234", {0xcd, 0x34, 0x12}},
    {"CMP $1234,X", {0xdd, 0x34, 0x12}}, {"CMP $1234,Y", {0xd9, 0x34, 0x12}},
    {"CMP ($12,X)", {0xc1, 0x12}}, {"CMP ($12),Y", {0xd1, 0x12}},
    {"CPX #$12", {0xe0, 0x12}}, {"CPX $12", {0xe4, 0x12}}, {"CPX $1234", {0xec, 0x34, 0x12}},
    {"CPY #$12", {0xc0, 0x12}}, {"CPY $12", {0xc4, 0x12}}, {"CPY $1234", {0xcc, 0x34, 0x12}},
    {"DEC $12", {0xc6, 0x12}}, {"DEC $12,X", {0xd6, 0x12}},
    {"DEC $1234", {0xce, 0x34, 0x12}}, {"DEC $1234,X", {0xde, 0x34, 0x12}},
    {"DEX", {0xca}}, {"DEY", {0x88}},
    {"EOR #$12", {0x49, 0x12}}, {"EOR $12", {0x45, 0x12}},
    {"EOR $12,X", {0x55, 0x12}}, {"EOR $1234", {0x4d, 0x34, 0x12}},
    {"EOR $1234,X", {0x5d, 0x34, 0x12}}, {"EOR $1234,Y", {0x59, 0x34, 0x12}},
    {"EOR ($12,X)", {0x41, 0x12}}, {"EOR ($12),Y", {0x51, 0x12}},
    {"INC $12", {0xe6, 0x12}}, {"INC $12,X", {0xf6, 0x12}},
    {"INC $1234", {0xee, 0x34, 0x12}}, {"INC $1234,X", {0xfe, 0x34, 0x12}},
    {"INX", {0xe8}}, {"INY", {0xc8}},
    {"JMP $1234", {0x4c, 0x34, 0x12}}, {"JMP ($1234)", {0x6c, 0x34, 0x12}},
    {"JSR $1234", {0x20, 0x34, 0x12}},
    {"LDA #$12", {0xa9, 0x12}}, {"LDA $12", {0xa5, 0x12}},
    {"LDA $12,X", {0xb5, 0x12}}, {"LDA $1234", {0xad, 0x34, 0x12}},
    {"LDA $1234,X", {0xbd, 0x34, 0x12}}, {"LDA $1234,Y", {0xb9, 0x34, 0x12}},
    {"LDA ($12,X)", {0xa1, 0x12}}, {"LDA ($12),Y", {0xb1, 0x12}},
    {"LDX #$12", {0xa2, 0x12}}, {"LDX $12", {0xa6, 0x12}}, {"LDX $12,Y", {0xb6, 0x12}},
    {"LDX $1234", {0xae, 0x34, 0x12}}, {"LDX $1234,Y", {0xbe, 0x34, 0x12}},
    {"LDY #$12", {0xa0, 0x12}}, {"LDY $12", {0xa4, 0x12}}, {"LDY $12,X", {0xb4, 0x12}},
    {"LDY $1234", {0xac, 0x34, 0x12}}, {"LDY $1234,X", {0xbc, 0x34, 0x12}},
    {"LSR A", {0x4a}}, {"LSR $12", {0x46, 0x12}}, {"LSR $12,X", {0x56, 0x12}},
    {"LSR $1234", {0x4e, 0x34, 0x12}}, {"LSR $1234,X", {0x5e, 0x34, 0x12}},
    {"NOP", {0xea}},
    {"ORA #$12", {0x09, 0x12}}, {"ORA $12", {0x05, 0x12}},
    {"ORA $12,X", {0x15, 0x12}}, {"ORA $1234", {0x0d, 0x34, 0x12}},
    {"ORA $1234,X", {0x1d, 0x34, 0x12}}, {"ORA $1234,Y", {0x19, 0x34, 0x12}},
    {"ORA ($12,X)", {0x01, 0x12}}, {"ORA ($12),Y", {0x11, 0x12}},
    {"PHA", {0x48}}, {"PHP", {0x08}}, {"PLA", {0x68}}, {"PLP", {0x28}},
    {"ROL A", {0x2a}}, {"ROL $12", {0x26, 0x12}}, {"ROL $12,X", {0x36, 0x12}},
    {"ROL $1234", {0x2e, 0x34, 0x12}}, {"ROL $1234,X", {0x3e, 0x34, 0x12}},
    {"ROR A", {0x6a}}, {"ROR $12", {0x66, 0x12}}, {"ROR $12,X", {0x76, 0x12}},
    {"ROR $1234", {0x6e, 0x34, 0x12}}, {"ROR $1234,X", {0x7e, 0x34, 0x12}},
    {"RTI", {0x40}}, {"RTS", {0x60}},
    {"SBC #$12", {0xe9, 0x12}}, {"SBC $12", {0xe5, 0x12}},
    {"SBC $12,X", {0xf5, 0x12}}, {"SBC $1234", {0xed, 0x34, 0x12}},
    {"SBC $1234,X", {0xfd, 0x34, 0x12}}, {"SBC $1234,Y", {0xf9, 0x34, 0x12}},
    {"SBC ($12,X)", {0xe1, 0x12}}, {"SBC ($12),Y", {0xf1, 0x12}},
    {"SEC", {0x38}}, {"SED", {0xf8}}, {"SEI", {0x78}},
    {"STA $12", {0x85, 0x12}}, {"STA $12,X", {0x95, 0x12}},
    {"STA $1234", {0x8d, 0x34, 0x12}}, {"STA $1234,X", {0x9d, 0x34, 0x12}},
    {"STA $1234,Y", {0x99, 0x34, 0x12}}, {"STA ($12,X)", {0x81, 0x12}}, {"STA ($12),Y", {0x91, 0x12}},
    {"STX $12", {0x86, 0x12}}, {"STX $12,Y", {0x96, 0x12}}, {"STX $1234", {0x8e, 0x34, 0x12}},
    {"STY $12", {0x84, 0x12}}, {"STY $12,X", {0x94, 0x12}}, {"STY $1234", {0x8c, 0x34, 0x12}},
    {"TAX", {0xaa}}, {"TAY", {0xa8}}, {"TSX", {0xba}}, {"TXA", {0x8a}}, {"TXS", {0x9a}}, {"TYA", {0x98}},
};
static_assert(std::size(official) == 151);
void expectCode(const Example &example) {
    const auto actual = matnes::translateAssemblyLine(example.source);
    if (actual.size() != example.bytes.size()) std::cout << "source: " << example.source << '\n';
    EXPECT_EQ(actual.size(), example.bytes.size());
    for (std::size_t i = 0; i < actual.size(); ++i) {
        if (static_cast<uint8_t>(actual[i]) != example.bytes[i]) std::cout << "source: " << example.source << '\n';
        EXPECT_EQ(static_cast<uint8_t>(actual[i]), example.bytes[i]);
    }
}
}

TEST_SUIT_BEGIN(Assembler)

TEST_CASE("All 151 official encodings match independent literal bytes") {
    std::array<bool, 256> seen{};
    for (const auto &example : official) {
        EXPECT_TRUE(!seen[example.bytes.front()]);
        seen[example.bytes.front()] = true;
        expectCode(example);
    }
    EXPECT_TRUE(getInstructionEnum(std::string{"XYZ"}) == Illegal);
}

TEST_CASE("Regression examples use little endian and distinct indexed modes") {
    for (const Example &example : {
        Example{"ADC $ABCD", {0x6d, 0xcd, 0xab}},
        Example{"LDA ($20),Y", {0xb1, 0x20}},
        Example{"LDX $20,Y", {0xb6, 0x20}},
        Example{"JMP ($1234)", {0x6c, 0x34, 0x12}},
        Example{"LDA $ABCD,X", {0xbd, 0xcd, 0xab}},
        Example{"LDA $ABCD,Y", {0xb9, 0xcd, 0xab}},
        Example{"STY $20,X", {0x94, 0x20}},
        Example{"STX $20,Y", {0x96, 0x20}},
    }) expectCode(example);
}

TEST_CASE("Byte bounds word bounds zero bytes whitespace and case are preserved") {
    for (const Example &example : {
        Example{" \tlda \t# $0\r", {0xa9, 0}}, Example{"ADC #$FF", {0x69, 0xff}},
        Example{"LDA $FF", {0xa5, 0xff}}, Example{"LDA $100", {0xad, 0, 1}},
        Example{"LDA $FFFF", {0xad, 0xff, 0xff}}, Example{"LDA $0000", {0xad, 0, 0}},
        Example{"lda ( $20 , x )", {0xa1, 0x20}}, Example{"LDA ( $20 ) , y", {0xb1, 0x20}},
        Example{"LDA $0020", {0xad, 0x20, 0}}, Example{"LDA $20,Y", {0xb9, 0x20, 0}},
        Example{"JMP $20", {0x4c, 0x20, 0}}, Example{"BNE $FF", {0xd0, 0xff}},
        Example{"BNE $00", {0xd0, 0}}, Example{"nop ; LDA #$GG is ignored", {0xea}},
    }) expectCode(example);
    EXPECT_TRUE(matnes::translateAssemblyLine(" \t\r").empty());
    EXPECT_TRUE(matnes::translateAssemblyLine(" ; comment-only").empty());
}

TEST_CASE("Unknown mnemonic illegal mode malformed text and invalid numbers are rejected") {
    for (const char *source : {
        "XYZ", "LDAX #$42", "LDA#$42", "NOP $20", "STA #$42", "LDA A", "ASL",
        "STY $20,Y", "LDX $20,X", "STX $0020,Y", "LDA ($20),X", "LDA ($20,Y)",
        "LDA ($1234,X)", "LDA ($1234),Y", "JMP #$1234", "BNE $100", "BNE $20,X",
        "LDA #$GG", "LDA $0G", "LDA $ABCDZ", "LDA #$100", "LDA $10000", "LDA $00000",
        "LDA $-1", "LDA #42", "LDA 0x20", "LDA #", "LDA $", "LDA ($", "LDA $AB CD",
        "LDA #$42 NOP", "LDA #$42,$10", "LDA $20,Z",
        "label:", ".org $C000", ".byte $42",
    }) {
        bool caught = false;
        try { (void)matnes::translateAssemblyLine(source); }
        catch (const std::invalid_argument &error) {
            caught = true;
            EXPECT_TRUE(std::string(error.what()).find(source) != std::string::npos);
        }
        EXPECT_TRUE(caught);
    }
}

TEST_CASE("Legacy stream API emits sequential binary bytes and zero fills the rest") {
    std::istringstream input("\r\nBRK\nLDA #$00\n  \t\nSTA $0000\nCLI");
    const auto memory = matnes::assembleCode(input);
    const std::vector<uint8_t> expected = {0, 0xa9, 0, 0x8d, 0, 0, 0x58};
    for (std::size_t i = 0; i < memory.size(); ++i) {
        EXPECT_EQ(memory[i], (i < expected.size() ? expected[i] : uint8_t{0}));
    }
}

TEST_CASE("Stream diagnostics identify the exact original source line") {
    std::istringstream input("LDA #$42\n\nSTY $20,Y\n");
    bool caught = false;
    try { (void)matnes::assembleCode(input); }
    catch (const std::invalid_argument &error) {
        caught = true;
        const std::string message(error.what());
        EXPECT_TRUE(message.find("line 3:") != std::string::npos);
        EXPECT_TRUE(message.find("STY $20,Y") != std::string::npos);
        EXPECT_TRUE(message.find("unsupported addressing mode") != std::string::npos);
    }
    EXPECT_TRUE(caught);
}

TEST_CASE("Output capacity is exact and overflow cannot silently truncate") {
    std::string source;
    for (unsigned i = 0; i < 2048; ++i) source += "NOP\n";
    std::istringstream exact(source);
    EXPECT_EQ(matnes::assembleCode(exact).back(), 0xea);
    source += "NOP\n";
    std::istringstream overflow(source);
    bool caught = false;
    try { (void)matnes::assembleCode(overflow); }
    catch (const std::invalid_argument &error) {
        caught = true;
        EXPECT_TRUE(std::string(error.what()).find("line 2049: program exceeds 2048-byte output") != std::string::npos);
    }
    EXPECT_TRUE(caught);
    std::istringstream broken("NOP\n");
    broken.setstate(std::ios::badbit);
    EXPECT_THROW(matnes::assembleCode(broken), std::runtime_error);
}

TEST_SUIT_END
