#include "assembler.h"
#include "mls-unit-test/unittest.h"

#include <sstream>
#include <vector>

namespace {
using namespace matnes;
static_assert(relativeBranchByte(0xc000, 0xc081) == 0x7f);
static_assert(relativeBranchByte(0xc07e, 0xc000) == 0x80);
static_assert(!relativeBranchByte(0xc000, 0xc082));
static_assert(!relativeBranchByte(0xc07f, 0xc000));
static_assert(relativeBranchByte(0xfffe, 0) == 0);
static_assert(relativeBranchByte(0, 0xffff) == 0xfd);
AssemblyImage assemble(const std::string &text, uint16_t origin = 0) {
    std::istringstream input(text);
    return assembleProgram(input, origin);
}
void expectBytes(const AssemblyImage &image, uint16_t origin, const std::vector<uint8_t> &expected) {
    EXPECT_EQ(image.bytes.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(image.bytes.at(static_cast<uint16_t>(origin + i)), expected[i]);
    }
}
void expectError(const std::string &text, std::size_t line, const std::string &reason) {
    bool caught = false;
    try { (void)assemble(text); }
    catch (const std::invalid_argument &error) {
        caught = true;
        const std::string message(error.what());
        EXPECT_TRUE(message.find("line " + std::to_string(line) + ":") != std::string::npos);
        EXPECT_TRUE(message.find(reason) != std::string::npos);
    }
    EXPECT_TRUE(caught);
}
}

TEST_SUIT_BEGIN(AssemblerProgram)

TEST_CASE("Forward and backward symbolic memory stay absolute even inside zero page") {
    const auto image = assemble("LDA target\nBNE target\n.byte $AA\ntarget: NOP\nLDA target\nlast: .word target\n");
    // target=6; neither LDA may shrink to zero page and move subsequent labels.
    expectBytes(image, 0, {0xad, 6, 0, 0xd0, 1, 0xaa, 0xea, 0xad, 6, 0, 6, 0});
    EXPECT_EQ(image.labels.at("TARGET"), 6);
    EXPECT_EQ(image.labels.at("LAST"), 10);
}

TEST_CASE("Branches resolve forward and backward from PC after their instruction") {
    const auto image = assemble(".org $C000\nagain: NOP\nBNE later\nBEQ again\nlater: RTS\n");
    expectBytes(image, 0xc000, {0xea, 0xd0, 2, 0xf0, 0xfb, 0x60});
    EXPECT_EQ(image.labels.at("AGAIN"), 0xc000);
    EXPECT_EQ(image.labels.at("LATER"), 0xc005);
}

TEST_CASE("Both signed branch limits work with labels and numeric targets") {
    const auto positive = assemble(".org $C000\nBNE far\n.org $C081\nfar: NOP\n");
    EXPECT_EQ(positive.bytes.size(), 3u);
    EXPECT_EQ(positive.bytes.at(0xc000), 0xd0);
    EXPECT_EQ(positive.bytes.at(0xc001), 0x7f);
    const auto negative = assemble(".org $C000\nback: NOP\n.org $C07E\nBNE back\n");
    EXPECT_EQ(negative.bytes.at(0xc07e), 0xd0);
    EXPECT_EQ(negative.bytes.at(0xc07f), 0x80);
    expectBytes(assemble("BNE $C081", 0xc000), 0xc000, {0xd0, 0x7f});
    expectBytes(assemble("BNE $C000", 0xc07e), 0xc07e, {0xd0, 0x80});
    expectError(".org $C000\nBNE far\n.org $C082\nfar: NOP", 2, "-128..127");
    expectError(".org $C000\nback: NOP\n.org $C07F\nBNE back", 4, "-128..127");
    expectError(".org $C000\nBNE $C082", 2, "-128..127");
    expectError(".org $C07F\nBNE $C000", 2, "-128..127");
}

TEST_CASE("Branch target calculation honors 16-bit PC wrap without wrapping output writes") {
    const auto forward = assemble("target: NOP\n.org $FFFE\nBNE target");
    EXPECT_EQ(forward.bytes.at(0xfffe), 0xd0);
    EXPECT_EQ(forward.bytes.at(0xffff), 0);
    const auto backward = assemble("BNE target\n.org $FFFF\ntarget: NOP");
    EXPECT_EQ(backward.bytes.at(0), 0xd0);
    EXPECT_EQ(backward.bytes.at(1), 0xfd);
    expectError(".org $FFFF\nBNE $0001", 2, "16-bit address space");
}

TEST_CASE("Byte and little-endian word lists resolve labels and preserve zero data") {
    const auto image = assemble(
        "; no output\n.org $0010 ; origin\nentry: .byte $00, $7f, $FF\n"
        ".word end, ENTRY, $ABCD ; forward and backward\nend: .byte entry\n");
    expectBytes(image, 0x10, {0, 0x7f, 0xff, 0x19, 0, 0x10, 0, 0xcd, 0xab, 0x10});
    EXPECT_EQ(image.labels.at("ENTRY"), 0x10);
    EXPECT_EQ(image.labels.at("END"), 0x19);
    EXPECT_TRUE(!image.bytes.contains(0)); // Holes are absent, not implicit data.
}

TEST_CASE("Comments label-only lines case and explicit origin argument are supported") {
    const auto image = assemble("; text\nLabel: ; anchor\n nop ; LDA #$GG is ignored\n .ByTe $42\n", 0x8000);
    expectBytes(image, 0x8000, {0xea, 0x42});
    EXPECT_EQ(image.labels.at("LABEL"), 0x8000);
    const auto empty = assemble(" \t; empty\n\n");
    EXPECT_TRUE(empty.bytes.empty());
    EXPECT_TRUE(empty.labels.empty());
}

TEST_CASE("Symbolic immediates and zero-page pointers resolve with range checks") {
    const auto image = assemble(".org $20\nptr: .byte $00\n.org $C000\nLDA #ptr\nLDA (ptr,X)\nLDA (ptr),Y\nJMP (ptr)");
    EXPECT_EQ(image.bytes.size(), 10u);
    EXPECT_EQ(image.bytes.at(0xc000), 0xa9);
    EXPECT_EQ(image.bytes.at(0xc001), 0x20);
    EXPECT_EQ(image.bytes.at(0xc002), 0xa1);
    EXPECT_EQ(image.bytes.at(0xc003), 0x20);
    EXPECT_EQ(image.bytes.at(0xc004), 0xb1);
    EXPECT_EQ(image.bytes.at(0xc005), 0x20);
    EXPECT_EQ(image.bytes.at(0xc006), 0x6c);
    EXPECT_EQ(image.bytes.at(0xc007), 0x20);
    EXPECT_EQ(image.bytes.at(0xc008), 0);
    expectError(".org $C000\nptr: NOP\nLDA #ptr", 3, "8-bit range");
    expectError(".org $C000\nptr: NOP\nLDA (ptr,X)", 3, "8-bit range");
    expectError(".org $C000\nptr: NOP\nLDA (ptr),Y", 3, "8-bit range");
    expectError(".org $C000\nptr: NOP\n.byte ptr", 3, "8-bit range");
}

TEST_CASE("Symbolic indexed and indirect word operands keep their locked mode") {
    const auto image = assemble(".org $C000\nLDA dest,X\nLDX dest,Y\nJMP (dest)\ndest: .word $1234\n");
    expectBytes(image, 0xc000, {0xbd, 9, 0xc0, 0xbe, 9, 0xc0, 0x6c, 9, 0xc0, 0x34, 0x12});
    // Absolute symbolic STX,Y is not silently narrowed to zp,Y after resolution.
    expectError("STX target,Y\ntarget: .byte $00", 1, "unsupported addressing mode");
}

TEST_CASE("Unresolved and duplicate labels report their actual source line") {
    for (const char *statement : {"LDA missing", "BNE missing", ".byte missing", ".word missing"}) {
        expectError(std::string("; line one\n") + statement, 2, "unresolved label 'MISSING'");
    }
    expectError("foo: NOP\n\nFoO: .byte $00", 3, "duplicate label 'FOO'");
    expectError("1bad: NOP", 1, "invalid label");
    expectError("foo-bar: NOP", 1, "invalid label");
    expectError(".org missing\nmissing: NOP", 1, "must be known in the first pass");
}

TEST_CASE("Overlapping origins and partial overlaps reject even zero-valued output") {
    expectError(".org $10\n.byte $00\n.org $10\n.byte $42", 3, "origin overlaps");
    expectError(".org $10\n.word $ABCD\n.org $0F\n.word $1234", 4, "output overlaps");
    expectError("NOP\n.org $0000", 2, "origin overlaps");
    const auto gaps = assemble(".org $10\n.byte $01\n.org $0F\n.byte $02");
    expectBytes(gaps, 0x0f, {2, 1});
}

TEST_CASE("Malformed directives lists and incomplete expressions fail explicitly") {
    for (const char *source : {".byte", ".word", ".org", ".unknown $00", ".byte $01,",
            ".word $01,, $02", ".byte $GG", ".byte $100", ".word $10000", ".org $10000",
            ".byte $01+", "LDA target+\ntarget: NOP"}) { // ASM4 made `$01+2` and `target+1` valid.
        bool caught = false;
        try { (void)assemble(source); }
        catch (const std::invalid_argument &error) {
            caught = true;
            EXPECT_TRUE(std::string(error.what()).find("line 1:") != std::string::npos);
        }
        EXPECT_TRUE(caught);
    }
}

TEST_CASE("Highest emitted address is legal but crossing it is never truncated") {
    const auto last = assemble(".org $FFFF\n.byte $00\n.org $0000\n.byte $42");
    EXPECT_EQ(last.bytes.at(0xffff), 0);
    EXPECT_EQ(last.bytes.at(0), 0x42);
    expectError(".org $FFFF\n.word $1234", 2, "16-bit address space");
    expectError(".org $FFFF\n.byte $42\n.byte $00", 3, "16-bit address space");
    expectError(".org $FFFF\nLDA #$42", 2, "16-bit address space");
    expectError(".org $FFFF\n.byte $42\nend:", 3, "label outside 16-bit");
}

TEST_CASE("RAM API accepts the new language but retains 2KiB bounds and zero fill") {
    std::istringstream input(".org $10\nstart: LDA #$42\nBNE start\n.word start");
    const auto memory = assembleCode(input);
    EXPECT_EQ(memory[0], 0);
    const std::vector<uint8_t> expected = {0xa9, 0x42, 0xd0, 0xfc, 0x10, 0};
    for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_EQ(memory[0x10 + i], expected[i]);
    std::istringstream edge(".org $07FF\n.byte $42");
    EXPECT_EQ(assembleCode(edge).back(), 0x42);
    std::istringstream overflow(".org $0800\nNOP");
    EXPECT_THROW(assembleCode(overflow), std::invalid_argument);
    // The originless ASM1 API still emits a raw displacement, without labels.
    const auto raw = translateAssemblyLine("BNE $FE");
    EXPECT_EQ(static_cast<uint8_t>(raw.at(1)), 0xfe);
    std::istringstream targets("BNE $0004\nNOP\nNOP\nBRK");
    EXPECT_EQ(assembleCode(targets).at(1), 2);
}

TEST_SUIT_END
