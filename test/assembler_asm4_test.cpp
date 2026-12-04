#include "assembler.h"
#include "mls-unit-test/unittest.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {
using namespace matnes;
namespace fs = std::filesystem;

AssemblyImage assemble(const std::string &text, uint16_t origin = 0) {
    std::istringstream input(text);
    return assembleProgram(input, origin);
}
void collectBytes(const AssemblyImage &image, uint16_t origin, std::size_t count, std::vector<uint8_t> &out) {
    for (std::size_t i = 0; i < count; ++i) {
        const auto found = image.bytes.find(static_cast<uint16_t>(origin + i));
        out.push_back(found == image.bytes.end() ? 0xee : found->second);
    }
}
bool sameBytes(const std::string &text, const std::vector<uint8_t> &expected, uint16_t origin = 0) {
    const auto image = assemble(text, origin);
    std::vector<uint8_t> actual;
    collectBytes(image, origin, expected.size(), actual);
    return actual == expected && image.bytes.size() == expected.size();
}
std::string errorOf(const std::string &text) {
    try {
        (void)assemble(text);
    } catch (const std::invalid_argument &error) {
        return error.what();
    }
    return "<no error>";
}
bool fails(const std::string &text, const std::string &reason) {
    return errorOf(text).find(reason) != std::string::npos;
}

// Scratch directory for include fixtures, removed at the end of each test.
struct TempDir {
    TempDir() {
        path = fs::temp_directory_path() / ("matnes-asm4-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() { fs::remove_all(path); }
    void write(const std::string &name, const std::string &content) const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary) << content;
    }
    fs::path path;
};
} // namespace

TEST_SUIT_BEGIN(AssemblerAsm4)

TEST_CASE("Decimal binary and character literals") {
    EXPECT_TRUE(sameBytes(".byte 123, %0101_0011, 'A', 'a', $7f, 0", {0x7b, 0x53, 0x41, 0x61, 0x7f, 0x00}));
    EXPECT_TRUE(sameBytes(".word 4660, %1111_0000_1010_0101", {0x34, 0x12, 0xa5, 0xf0}));
    EXPECT_TRUE(sameBytes("LDA #'z'\nLDX #%1\nLDY #255", {0xa9, 0x7a, 0xa2, 0x01, 0xa0, 0xff}));
    EXPECT_TRUE(sameBytes(".byte '\\n', '\\'', '\\\\'", {0x0a, 0x27, 0x5c}));
}

TEST_CASE("Expressions follow C precedence with left associativity") {
    EXPECT_TRUE(sameBytes(".byte 2+3*4, (2+3)*4, 10-2-3, 100/7", {14, 20, 5, 14}));
    EXPECT_TRUE(sameBytes(".byte 1<<4|1, $F0 & $3C ^ $FF, $F0 >> 4 + 1", {0x11, 0xcf, 0x07}));
    EXPECT_TRUE(sameBytes(".word $1234 >> 4, $12 << 8 | $34, -1 + 2", {0x23, 0x01, 0x34, 0x12, 0x01, 0x00}));
    EXPECT_TRUE(sameBytes("LDA #(1 + 2) * 3", {0xa9, 0x09}));
}

TEST_CASE("Low and high byte operators work on constants and forward labels") {
    EXPECT_TRUE(sameBytes("TARGET = $ABCD\nLDA #<TARGET\nLDX #>TARGET\n.byte <$1234, >$1234",
                          {0xa9, 0xcd, 0xa2, 0xab, 0x34, 0x12}));
    EXPECT_TRUE(sameBytes(".org $C000\nLDA #<data\nLDY #>data+1\ndata: .byte >(data+$100)",
                          {0xa9, 0x04, 0xa0, 0xc1, 0xc1}, 0xc000));
}

TEST_CASE("Constants: earlier ones may select zero page, later ones and labels stay absolute") {
    EXPECT_TRUE(sameBytes("PTR = $10\nLDA PTR\nSTA PTR+1,X\nLDA (PTR),Y", {0xa5, 0x10, 0x95, 0x11, 0xb1, 0x10}));
    EXPECT_TRUE(sameBytes("LDA LATER\nLATER = $10", {0xad, 0x10, 0x00}));
    EXPECT_TRUE(sameBytes("TOP = $FF\nLDA TOP\nLDA TOP+1", {0xa5, 0xff, 0xad, 0x00, 0x01}));
    EXPECT_TRUE(sameBytes("LDA 16\nLDA $0010\nLDA $10", {0xa5, 0x10, 0xad, 0x10, 0x00, 0xa5, 0x10}));
    EXPECT_TRUE(sameBytes("BASE = $0200\nOFFSET = BASE + 3\nSTA OFFSET", {0x8d, 0x03, 0x02}));
    EXPECT_TRUE(sameBytes(".org $10\nvar: .res 1\n.org $C000\nLDA var\nVAR_PTR = var\nLDA VAR_PTR",
                          {0xad, 0x10, 0x00, 0xa5, 0x10}, 0xc000));
    const auto image = assemble("A1 = B1 + 1\nB1 = 4\n.byte A1");
    EXPECT_EQ(image.bytes.at(0), 5);
    EXPECT_EQ(image.constants.at("A1"), 5);
    EXPECT_EQ(image.constants.at("B1"), 4);
}

TEST_CASE("Reserve and align advance without emitting unless a fill is given") {
    const auto image = assemble(".org $10\nfirst: .res 2\nsecond: .res 1\n.org $C001\nnext: .align 4\naligned: NOP\n"
                                ".res 3, $EA\n.align 8, 0\nend:");
    EXPECT_EQ(image.labels.at("FIRST"), 0x10);
    EXPECT_EQ(image.labels.at("SECOND"), 0x12);
    EXPECT_EQ(image.labels.at("ALIGNED"), 0xc004);
    EXPECT_EQ(image.labels.at("END"), 0xc008);
    EXPECT_TRUE(!image.bytes.contains(0x10));
    EXPECT_TRUE(!image.bytes.contains(0xc001));
    std::vector<uint8_t> bytes;
    collectBytes(image, 0xc004, 4, bytes);
    EXPECT_TRUE(bytes == (std::vector<uint8_t>{0xea, 0xea, 0xea, 0xea}));
    EXPECT_EQ(image.bytes.size(), 4u);
    EXPECT_TRUE(sameBytes(".align 1\n.res 0\nNOP", {0xea}));
}

TEST_CASE("ASCII strings keep case and escapes and mix with bytes") {
    EXPECT_TRUE(sameBytes(".ascii \"Hej; ok\\n\"", {'H', 'e', 'j', ';', ' ', 'o', 'k', '\n'}));
    EXPECT_TRUE(sameBytes(".byte \"ab\", 0, 'C' ; comment \"x\"", {'a', 'b', 0, 'C'}));
    EXPECT_TRUE(sameBytes("label: .ascii \"a:b=c\"", {'a', ':', 'b', '=', 'c'}));
}

TEST_CASE("Local labels are scoped to the preceding global label") {
    const auto image = assemble("first:\n@loop: DEX\nBNE @loop\nsecond:\n@loop: DEY\nBNE @loop\nJMP @loop");
    std::vector<uint8_t> bytes;
    collectBytes(image, 0, 9, bytes);
    EXPECT_TRUE(bytes == (std::vector<uint8_t>{0xca, 0xd0, 0xfd, 0x88, 0xd0, 0xfd, 0x4c, 0x03, 0x00}));
    EXPECT_EQ(image.labels.at("FIRST@LOOP"), 0);
    EXPECT_EQ(image.labels.at("SECOND@LOOP"), 3);
    EXPECT_TRUE(sameBytes("main:\nBNE @done\nNOP\n@done: RTS", {0xd0, 0x01, 0xea, 0x60}));
    EXPECT_TRUE(fails("first:\n@a: NOP\nsecond:\nJMP @a", "unresolved label '@A'"));
    EXPECT_TRUE(fails("first:\n@a: NOP\n@A: NOP", "duplicate label 'FIRST@A'"));
}

TEST_CASE("Too large values and malformed literals are errors, never truncated") {
    EXPECT_TRUE(fails(".byte 256", "8-bit range"));
    EXPECT_TRUE(fails("LDA #300", "8-bit range"));
    EXPECT_TRUE(fails("LDA #-1", "8-bit range"));
    EXPECT_TRUE(fails(".word 70000", "16-bit range"));
    EXPECT_TRUE(fails("JMP $FFFF+1", "16-bit range"));
    EXPECT_TRUE(fails("LDA (300),Y", "8-bit range"));
    EXPECT_TRUE(fails(".byte <70000", "16-bit range"));
    EXPECT_TRUE(fails(".byte %1_0000_0000_0000_0000", "16 bits"));
    EXPECT_TRUE(fails(".byte 99999999999", "too large"));
    EXPECT_TRUE(fails(".byte 1/0", "division by zero"));
    EXPECT_TRUE(fails(".byte 'ab'", "one character"));
    EXPECT_TRUE(fails(".ascii \"open", "unterminated string"));
    EXPECT_TRUE(fails(".ascii \"\\q\"", "unknown escape"));
    EXPECT_TRUE(fails(".ascii $41", ".ascii expects quoted strings"));
    EXPECT_TRUE(fails(".byte 12abc", "invalid number"));
    EXPECT_TRUE(fails("A1 = B1\nB1 = A1\n.byte A1", "circular definition"));
    EXPECT_TRUE(fails("X1 = 1\nX1 = 2", "duplicate symbol 'X1'"));
    EXPECT_TRUE(fails("ONE = 1\nONE: NOP", "duplicate label 'ONE'"));
    EXPECT_TRUE(fails(".res later\nlater: NOP", "must be known in the first pass"));
    EXPECT_TRUE(fails(".align 0", "1..65536"));
    EXPECT_TRUE(fails(".byte 1 +", "expected an expression"));
    EXPECT_TRUE(fails(".byte (1", "expected ')'"));
    EXPECT_TRUE(fails("LDA #1 ? 2", "unexpected character"));
}

TEST_CASE("Include and incbin resolve relative to the including file") {
    TempDir dir;
    dir.write("main.asm", ".org $C000\nstart: LDA #VALUE\n.include \"sub/defs.asm\" ; comment\nJMP start\n");
    dir.write("sub/defs.asm", "VALUE = 7\nblob: .incbin \"data.bin\"\n.incbin \"data.bin\", 1, 2\n");
    dir.write("sub/data.bin", std::string("\x01\x02\x03\x04", 4));
    const auto image = assembleFile(dir.path / "main.asm");
    std::vector<uint8_t> bytes;
    collectBytes(image, 0xc000, 11, bytes);
    EXPECT_TRUE(bytes == (std::vector<uint8_t>{0xa9, 7, 1, 2, 3, 4, 2, 3, 0x4c, 0x00, 0xc0}));
    EXPECT_EQ(image.labels.at("BLOB"), 0xc002);
}

TEST_CASE("Include errors name the file and line and cycles are rejected") {
    TempDir dir;
    dir.write("main.asm", "NOP\n.include \"inc.asm\"\n");
    dir.write("inc.asm", "NOP\nLDA #$100\n");
    std::string message;
    try { (void)assembleFile(dir.path / "main.asm"); } catch (const std::invalid_argument &error) { message = error.what(); }
    EXPECT_TRUE(message.find("inc.asm: line 2:") != std::string::npos);
    EXPECT_TRUE(message.find("$100") != std::string::npos);

    dir.write("a.asm", ".include \"b.asm\"\n");
    dir.write("b.asm", "NOP\n.include \"a.asm\"\n");
    message.clear();
    try { (void)assembleFile(dir.path / "a.asm"); } catch (const std::invalid_argument &error) { message = error.what(); }
    EXPECT_TRUE(message.find("include cycle") != std::string::npos);
    EXPECT_TRUE(message.find("b.asm: line 2:") != std::string::npos);

    dir.write("missing.asm", "NOP\n.include \"nowhere.asm\"\n.incbin \"nowhere.bin\"\n");
    message.clear();
    try { (void)assembleFile(dir.path / "missing.asm"); } catch (const std::invalid_argument &error) { message = error.what(); }
    EXPECT_TRUE(message.find("missing.asm: line 2: cannot open include file") != std::string::npos);
    dir.write("missing-bin.asm", "NOP\n.incbin \"nowhere.bin\"\n");
    message.clear();
    try { (void)assembleFile(dir.path / "missing-bin.asm"); } catch (const std::invalid_argument &error) { message = error.what(); }
    EXPECT_TRUE(message.find("missing-bin.asm: line 2: cannot open .incbin file") != std::string::npos);
    dir.write("label.asm", "x: .include \"inc.asm\"\n");
    message.clear();
    try { (void)assembleFile(dir.path / "label.asm"); } catch (const std::invalid_argument &error) { message = error.what(); }
    EXPECT_TRUE(message.find("stand alone") != std::string::npos);
}

TEST_SUIT_END
