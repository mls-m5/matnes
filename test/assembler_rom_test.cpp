#include "assembler_rom.h"
#include "mls-unit-test/unittest.h"
#include "nrom.h"

#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

namespace {
using namespace matnes;
static_assert(nromAssemblyOffset(0xc000) == 0);
static_assert(nromAssemblyOffset(0xffff) == 0x3fff);
static_assert(!nromAssemblyOffset(0xbfff));
AssemblyImage goldenImage() {
    // Independent bytes: these are not assembled to obtain the expected ROM.
    return {{{0xc123, 0xa9}, {0xc124, 0x42}, {0xc125, 0x85}, {0xc126, 0x10},
             {0xc127, 0x4c}, {0xc128, 0x27}, {0xc129, 0xc1}, {0xc12a, 0x40},
             {0xfffa, 0x2a}, {0xfffb, 0xc1}, {0xfffc, 0x23}, {0xfffd, 0xc1},
             {0xfffe, 0x2a}, {0xffff, 0xc1}}, {}};
}
void expectRomBytes(const std::string &bytes) {
    const std::vector<uint8_t> header = {'N', 'E', 'S', 0x1a, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    EXPECT_EQ(bytes.size(), 16400u);
    for (std::size_t i = 0; i < header.size(); ++i) EXPECT_EQ(static_cast<uint8_t>(bytes[i]), header[i]);
    const auto golden = goldenImage();
    for (std::size_t offset = 0; offset < 16384; ++offset) {
        const auto address = static_cast<uint16_t>(0xc000u + offset);
        const auto found = golden.bytes.find(address);
        const uint8_t expected = found == golden.bytes.end() ? 0xff : found->second;
        EXPECT_EQ(static_cast<uint8_t>(bytes[16 + offset]), expected);
    }
}
void expectInvalid(const AssemblyImage &image, const std::string &reason) {
    bool caught = false;
    try { (void)buildNromAssembly(image); }
    catch (const std::invalid_argument &error) {
        caught = true;
        EXPECT_TRUE(std::string(error.what()).find(reason) != std::string::npos);
    }
    EXPECT_TRUE(caught);
}
}

TEST_SUIT_BEGIN(AssemblerRom)

TEST_CASE("Fixed mapper0 profile serializes exact independent header code vectors and FF gaps") {
    const auto rom = buildNromAssembly(goldenImage());
    EXPECT_EQ(rom.header.mapper(), 0u);
    EXPECT_EQ(rom.progRomData.size(), 16384u);
    EXPECT_TRUE(rom.charRomData.empty());
    EXPECT_TRUE(rom.trainerData.empty());
    std::ostringstream output(std::ios::binary);
    EXPECT_TRUE(cartrige::saveRom(rom, output));
    expectRomBytes(output.str());
}

TEST_CASE("Every vector byte must be explicit rather than supplied by padding") {
    for (unsigned address = 0xfffa; address <= 0xffff; ++address) {
        auto image = goldenImage();
        image.bytes.erase(static_cast<uint16_t>(address));
        expectInvalid(image, "missing explicit");
    }
    expectInvalid({}, "missing explicit NMI");
}

TEST_CASE("All three vectors reject targets outside code or inside uninitialized gaps") {
    for (const uint16_t vector : {uint16_t{0xfffa}, uint16_t{0xfffc}, uint16_t{0xfffe}}) {
        for (const uint16_t target : {uint16_t{0x8000}, uint16_t{0}, uint16_t{0xfffa}, uint16_t{0xc200}}) {
            auto image = goldenImage();
            image.bytes[vector] = static_cast<uint8_t>(target & 0xffu);
            image.bytes[static_cast<uint16_t>(vector + 1u)] = static_cast<uint8_t>(target >> 8);
            expectInvalid(image, target == 0xc200 ? "no explicitly emitted byte" : "outside code range");
        }
    }
}

TEST_CASE("Emission outside C000 FFFF is rejected even in the hardware PRG mirror") {
    for (const uint16_t address : {uint16_t{0}, uint16_t{0x6000}, uint16_t{0x8000}, uint16_t{0xbfff}}) {
        auto image = goldenImage();
        image.bytes[address] = 0x42;
        expectInvalid(image, "outside PRG window");
    }
}

TEST_CASE("ROM assembly defaults to C000 but still requires explicit vectors") {
    std::istringstream input("entry: NOP\n.org $FFFA\n.word entry, entry, entry\n");
    const auto rom = assembleNrom(input);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData.at(0)), 0xea);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData.at(0x3ffc)), 0);
    EXPECT_EQ(static_cast<uint8_t>(rom.progRomData.at(0x3ffd)), 0xc0);
    std::istringstream incomplete("NOP\n");
    EXPECT_THROW(assembleNrom(incomplete), std::invalid_argument);
    std::istringstream bad("NOP\nSTA #$42\n");
    EXPECT_THROW(assembleNrom(bad), std::invalid_argument);
}

TEST_CASE("saveRom stream errors remain detectable for the atomic writer") {
    const auto rom = buildNromAssembly(goldenImage());
    std::ostringstream broken;
    broken.setstate(std::ios::badbit);
    EXPECT_TRUE(!cartrige::saveRom(rom, broken));
}

#ifdef MATNES_GENERATED_ROM
TEST_CASE("Real CLI generated ROM matches every byte then boots and stores 42 after five ticks") {
    std::ifstream input(MATNES_GENERATED_ROM, std::ios::binary);
    EXPECT_TRUE(static_cast<bool>(input));
    const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    expectRomBytes(bytes);
    const auto rom = cartrige::loadRom(MATNES_GENERATED_ROM);
    EXPECT_EQ(rom.header.mapper(), 0u);
    EXPECT_EQ(rom.header.chRomSize, 0);
    EXPECT_TRUE(rom.charRomData.empty());
    NromMachine machine(rom);
    EXPECT_EQ(machine.cpu().PC(), 0xc123);
    EXPECT_EQ(machine.cpu().cycles(), 7u);
    for (unsigned cycle = 0; cycle < 5; ++cycle) machine.tick();
    EXPECT_EQ(machine.cpu().peek(0x0010).value(), 0x42);
    EXPECT_EQ(machine.cpu().cycles(), 12u);
    EXPECT_EQ(machine.cpu().PC(), 0xc127);
    EXPECT_TRUE(machine.cpu().atInstructionBoundary());
    for (unsigned cycle = 0; cycle < 3; ++cycle) machine.tick();
    EXPECT_EQ(machine.cpu().PC(), 0xc127);
}
#endif

TEST_SUIT_END
