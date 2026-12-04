#include "loadnes.h"
#include "mls-unit-test/unittest.h"

#include <array>
#include <sstream>
#include <string>

namespace {
using namespace matnes::cartrige;

// Synthetic .nes image: 16 header bytes followed by zero payload of the given size.
std::string image(const std::array<uint8_t, 16> &header, std::size_t payload) {
    std::string bytes(header.begin(), header.end());
    bytes.append(payload, '\0');
    return bytes;
}

RomData load(const std::string &bytes) {
    std::istringstream input(bytes);
    return loadRom(input);
}

std::string loadError(const std::string &bytes) {
    try {
        (void)load(bytes);
    } catch (const std::runtime_error &error) {
        return error.what();
    }
    return {};
}

// Same layout as the Scandinavian Mr. Gimmick NES 2.0 header (no game data).
constexpr std::array<uint8_t, 16> gimmickShape = {'N', 'E', 'S', 0x1a, 0x10, 0x10, 0x50, 0x48,
                                                  0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x01};
} // namespace

TEST_SUIT_BEGIN(Nes2Header)

TEST_CASE("NES 2.0 header with mapper 69 PAL timing and no RAM loads") {
    const auto rom = load(image(gimmickShape, 256 * 1024 + 128 * 1024));
    EXPECT_TRUE(rom.header.isNes2());
    EXPECT_EQ(rom.header.mapper(), 69u);
    EXPECT_EQ(rom.header.submapper(), 0u);
    EXPECT_EQ(rom.progRomData.size(), 256u * 1024u);
    EXPECT_EQ(rom.charRomData.size(), 128u * 1024u);
    EXPECT_TRUE(rom.header.timing() == HeaderTiming::Pal);
    EXPECT_EQ(rom.header.prgRamSize(), 0u);
    EXPECT_EQ(rom.header.prgNvramSize(), 0u);
    EXPECT_EQ(rom.header.chrRamSize(), 0u);
}

TEST_CASE("Byte 8 extends the mapper and carries the submapper") {
    auto header = gimmickShape;
    header[8] = 0x21;
    header[4] = 1;
    header[5] = 0;
    const auto rom = load(image(header, 16384));
    EXPECT_EQ(rom.header.mapper(), 0x145u);
    EXPECT_EQ(rom.header.submapper(), 2u);
}

TEST_CASE("Byte 9 MSB nibbles extend PRG and CHR sizes") {
    auto header = gimmickShape;
    header[4] = 0x00;
    header[5] = 0x02;
    header[9] = 0x11; // PRG 0x100 x 16 KiB, CHR 0x102 x 8 KiB.
    const auto rom = load(image(header, 0x100 * 16384 + 0x102 * 8192));
    EXPECT_EQ(rom.progRomData.size(), 0x100u * 16384u);
    EXPECT_EQ(rom.charRomData.size(), 0x102u * 8192u);
    EXPECT_TRUE(loadError(image(header, 0x100 * 16384)).find("Truncated") != std::string::npos);
}

TEST_CASE("Bytes 10 and 11 are RAM shift counts and byte 12 is timing") {
    auto header = gimmickShape;
    header[10] = 0x77;
    header[11] = 0x07;
    for (uint8_t timing = 0; timing < 4; ++timing) {
        header[12] = timing;
        const auto rom = load(image(header, 256 * 1024 + 128 * 1024));
        EXPECT_EQ(rom.header.prgRamSize(), 8192u);
        EXPECT_EQ(rom.header.prgNvramSize(), 8192u);
        EXPECT_EQ(rom.header.chrRamSize(), 8192u);
        EXPECT_EQ(rom.header.chrNvramSize(), 0u);
        EXPECT_EQ(static_cast<unsigned>(*rom.header.timing()), static_cast<unsigned>(timing));
    }
}

TEST_CASE("Unsupported NES 2.0 features fail with explicit messages") {
    auto exponent = gimmickShape;
    exponent[9] = 0x0f;
    EXPECT_TRUE(loadError(image(exponent, 0)).find("exponent") != std::string::npos);
    auto chrExponent = gimmickShape;
    chrExponent[9] = 0xf0;
    EXPECT_TRUE(loadError(image(chrExponent, 0)).find("exponent") != std::string::npos);
    auto vs = gimmickShape;
    vs[7] = 0x49; // Vs. System console type.
    EXPECT_TRUE(loadError(image(vs, 384 * 1024)).find("console type") != std::string::npos);
    auto misc = gimmickShape;
    misc[14] = 0x01;
    EXPECT_TRUE(loadError(image(misc, 384 * 1024)).find("miscellaneous") != std::string::npos);
    auto empty = gimmickShape;
    empty[4] = 0;
    EXPECT_TRUE(loadError(image(empty, 128 * 1024)).find("no PRG") != std::string::npos);
}

TEST_CASE("iNES 1.0 ignores junk in bytes 8 to 15") {
    std::array<uint8_t, 16> header = {'N', 'E', 'S', 0x1a, 1, 0, 0x00, 0x00, 'D', 'i', 's', 'k', 'D', 'u', 'd', 'e'};
    const auto rom = load(image(header, 16384));
    EXPECT_TRUE(!rom.header.isNes2());
    EXPECT_EQ(rom.header.mapper(), 0u);
    EXPECT_TRUE(!rom.header.timing());
    EXPECT_EQ(rom.header.prgRamSize(), 0u);
    EXPECT_EQ(rom.progRomData.size(), 16384u);
}

TEST_SUIT_END
