#include "assembler_rom.h"
#include "cartridge.h"
#include "mls-unit-test/unittest.h"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
using namespace matnes;
namespace fs = std::filesystem;

AssemblyImage assemble(const std::string &text, uint16_t origin) {
    std::istringstream input(text);
    return assembleProgram(input, origin);
}
const std::string vectors = "\n.org $FFFA\n.word reset, reset, reset\n";

std::string errorOf(const std::string &text, const NromLayout &layout) {
    try {
        (void)buildNrom(assemble(text, nromPrgStart(layout)), layout);
    } catch (const std::invalid_argument &error) {
        return error.what();
    }
    return "<no error>";
}
} // namespace

TEST_SUIT_BEGIN(AssemblerNrom)

TEST_CASE("NROM-256 places 32 KiB PRG at $8000 with CHR-RAM by default") {
    NromLayout layout;
    layout.prgKiB = 32;
    const auto rom = buildNrom(assemble("reset: NOP\n.org $C000\n.byte $42" + vectors, 0x8000), layout);
    EXPECT_EQ(rom.header.romSize, 2);
    EXPECT_EQ(rom.header.chRomSize, 0);
    EXPECT_EQ(rom.header.flags6, 0);
    EXPECT_EQ(rom.progRomData.size(), 32768u);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[0]), 0xea);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[0x4000]), 0x42);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[1]), 0xff); // Gap fill.
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[0x7ffc]), 0x00);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[0x7ffd]), 0x80);
    EXPECT_TRUE(errorOf(".org $7FFF\n.byte 1\n.org $8000\nreset: NOP" + vectors, layout).find("outside PRG window $8000..$FFFF") != std::string::npos);
    NromLayout small;
    EXPECT_TRUE(errorOf(".org $8000\nreset: NOP" + vectors, small).find("outside PRG window $C000..$FFFF") != std::string::npos);
    NromLayout bad;
    bad.prgKiB = 8;
    EXPECT_THROW(buildNrom(assemble("reset: NOP" + vectors, 0xc000), bad), std::invalid_argument);
}

TEST_CASE("The CHR segment fills 8 KiB CHR-ROM in its own address space") {
    const auto image = assemble(".segment \"CHR\"\ntile0: .byte $11\n.org $1FFF\n.byte $22\n"
                                ".segment \"code\"\nreset: LDA #<tile1\n.segment \"CHR\"\n.org $0010\ntile1: .res 16, $33\n"
                                ".segment \"CODE\"\nJMP reset" + vectors, 0xc000);
    EXPECT_EQ(image.labels.at("TILE0"), 0x0000);
    EXPECT_EQ(image.labels.at("TILE1"), 0x0010);
    EXPECT_EQ(image.labels.at("RESET"), 0xc000);
    EXPECT_EQ(image.bytes.at(0xc001), 0x10);
    EXPECT_EQ(image.bytes.at(0xc002), 0x4c); // Code continues after the CHR detour.
    EXPECT_EQ(image.chr.size(), 18u);
    NromLayout layout;
    layout.verticalMirroring = true;
    const auto rom = buildNrom(image, layout);
    EXPECT_EQ(rom.header.chRomSize, 1);
    EXPECT_EQ(rom.header.flags6, 1);
    EXPECT_EQ(rom.charRomData.size(), 8192u);
    EXPECT_EQ(static_cast<uint8_t>(rom.charRomData[0]), 0x11);
    EXPECT_EQ(static_cast<uint8_t>(rom.charRomData[1]), 0x00); // CHR gaps are zero.
    EXPECT_EQ(static_cast<uint8_t>(rom.charRomData[0x10]), 0x33);
    EXPECT_EQ(static_cast<uint8_t>(rom.charRomData[0x1fff]), 0x22);
    Cartridge cartridge(rom);
    EXPECT_EQ(cartridge.ppuPeek(0x1fff).value(), 0x22);
    EXPECT_EQ(cartridge.ciramPage(0x2400), 1); // Vertical mirroring.
}

TEST_CASE("CHR segment bounds and segment names are checked") {
    std::string message;
    try { (void)assemble(".segment \"CHR\"\n.org $1FFF\n.byte 1, 2", 0); } catch (const std::invalid_argument &e) { message = e.what(); }
    EXPECT_TRUE(message.find("CHR segment exceeds 8 KiB") != std::string::npos);
    message.clear();
    try { (void)assemble(".segment \"CHR\"\n.org $2000", 0); } catch (const std::invalid_argument &e) { message = e.what(); }
    EXPECT_TRUE(message.find("CHR origin outside") != std::string::npos);
    message.clear();
    try { (void)assemble(".segment \"DATA\"", 0); } catch (const std::invalid_argument &e) { message = e.what(); }
    EXPECT_TRUE(message.find("unknown segment") != std::string::npos);
    message.clear();
    try { (void)assemble(".segment \"CHR\"\n.byte 1\n.org $0000\n.byte 2", 0); } catch (const std::invalid_argument &e) { message = e.what(); }
    EXPECT_TRUE(message.find("origin overlaps") != std::string::npos);
}

TEST_CASE("A CHR file is padded to 8 KiB and conflicts are rejected") {
    NromLayout layout;
    layout.chrData = std::string(16, '\x7e');
    const auto rom = buildNrom(assemble("reset: NOP" + vectors, 0xc000), layout);
    EXPECT_EQ(rom.charRomData.size(), 8192u);
    EXPECT_EQ(static_cast<uint8_t>(rom.charRomData[15]), 0x7e);
    EXPECT_EQ(static_cast<uint8_t>(rom.charRomData[16]), 0x00);
    EXPECT_TRUE(errorOf(".segment \"CHR\"\n.byte 1\n.segment \"CODE\"\nreset: NOP" + vectors, layout).find("both") != std::string::npos);
    layout.chrData = std::string(8193, '\0');
    EXPECT_TRUE(errorOf("reset: NOP" + vectors, layout).find("NROM holds 8192") != std::string::npos);
}

TEST_CASE("CHR data can be included with .incbin inside the CHR segment") {
    const auto dir = fs::temp_directory_path() / "matnes-asm5-incbin";
    fs::create_directories(dir);
    std::ofstream(dir / "tiles.chr", std::ios::binary) << std::string("\x01\x02\x03", 3);
    std::ofstream(dir / "main.asm") << ".org $C000\nreset: NOP\n.segment \"CHR\"\n.org $0100\n.incbin \"tiles.chr\"\n"
                                       ".segment \"CODE\"\n.org $FFFA\n.word reset, reset, reset\n";
    const auto rom = buildNromAssembly(assembleFile(dir / "main.asm"));
    fs::remove_all(dir);
    EXPECT_EQ(static_cast<uint8_t>(rom.charRomData[0x100]), 1);
    EXPECT_EQ(static_cast<uint8_t>(rom.charRomData[0x102]), 3);
}

TEST_CASE("FME-7 layout: BANKn segments fill switchable banks, CODE the fixed last bank") {
    const auto image = assemble(".segment \"BANK2\"\n.org $A000\ndata: .byte $22\n.org $BFFF\n.byte $2F\n"
                                ".segment \"BANK0\"\n.org $8000\n.byte $00\n"
                                ".segment \"CODE\"\n.org $E000\nreset: LDA data\n.org $FFFA\n.word reset, reset, reset\n",
                                0xe000);
    EXPECT_EQ(image.labels.at("DATA"), 0xa000);
    const auto rom = buildFme7(image, Fme7Layout{64, std::string(2048, '\x11')});
    EXPECT_EQ(rom.header.mapper(), 69u);
    EXPECT_EQ(rom.progRomData.size(), 65536u);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[2 * 8192]), 0x22);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[2 * 8192 + 0x1fff]), 0x2f);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[7 * 8192]), 0xad); // LDA abs in the fixed bank.
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData[1 * 8192]), 0xff); // Unused bank padding.
    EXPECT_EQ(rom.charRomData.size(), 8192u);
    EXPECT_EQ(rom.header.chRomSize, 1);
    const auto error = [](const std::string &text, unsigned kib, const std::string &chr) {
        try { (void)buildFme7(assemble(text, 0xe000), Fme7Layout{kib, chr}); } catch (const std::invalid_argument &e) { return std::string(e.what()); }
        return std::string("<none>");
    };
    const std::string tail = ".segment \"CODE\"\n.org $E000\nreset: NOP\n.org $FFFA\n.word reset, reset, reset\n";
    EXPECT_TRUE(error(".segment \"BANK7\"\n.org $8000\n.byte 1\n" + tail, 64, std::string(1024, '\0')).find("does not exist") != std::string::npos);
    EXPECT_TRUE(error(".segment \"BANK1\"\n.org $E000\n.byte 1\n" + tail, 64, std::string(1024, '\0')).find("switchable windows") != std::string::npos);
    EXPECT_TRUE(error(".segment \"BANK1\"\n.org $8000\n.byte 1\n.org $A000\n.byte 2\n" + tail, 64, std::string(1024, '\0')).find("twice") != std::string::npos);
    EXPECT_TRUE(error(".org $C000\n.byte 1\n" + tail, 64, std::string(1024, '\0')).find("fixed bank") != std::string::npos);
    EXPECT_TRUE(error(tail, 48, std::string(1024, '\0')).find("power of two") != std::string::npos);
    EXPECT_TRUE(error(tail, 64, std::string(1000, '\0')).find("whole KiB") != std::string::npos);
    std::string message;
    try { (void)assemble(".segment \"BANK64\"", 0); } catch (const std::invalid_argument &e) { message = e.what(); }
    EXPECT_TRUE(message.find("BANK0..BANK63") != std::string::npos);
}

TEST_SUIT_END
