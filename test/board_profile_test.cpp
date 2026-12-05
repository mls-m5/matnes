#include "board_profile.h"
#include "cartridge.h"
#include "mls-unit-test/unittest.h"

#include <array>
#include <string>

namespace {
using namespace matnes;

constexpr uint32_t batmanCrc = 0x03ec46afu;
constexpr uint32_t gimmickCrc = 0xa713dd30u;
constexpr uint32_t batmanEuropeCrc = 0xba327fd9u;

std::array<uint32_t, 256> crcTable() {
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t value = i;
        for (int bit = 0; bit < 8; ++bit) value = (value & 1u) ? (value >> 1) ^ 0xedb88320u : value >> 1;
        table[i] = value;
    }
    return table;
}

// Overwrite the last four bytes of `data` so that crc32(data, previous) == target.
// Standard CRC forcing: walk the register backwards through four table steps.
void forceCrc(std::string &data, uint32_t previous, uint32_t target) {
    const auto table = crcTable();
    const uint32_t before = ~crc32(std::string_view(data).substr(0, data.size() - 4), previous);
    uint32_t reg = ~target;
    for (int step = 0; step < 4; ++step) {
        uint32_t index = 0;
        while ((table[index] >> 24) != (reg >> 24)) ++index;
        reg = ((reg ^ table[index]) << 8) | index;
    }
    const uint32_t patch = reg ^ before;
    for (int i = 0; i < 4; ++i) data[data.size() - 4 + i] = static_cast<char>((patch >> (8 * i)) & 0xffu);
}

// Synthetic, non-game data whose PRG+CHR CRC is forced to a reference value.
cartrige::RomData syntheticDump(std::size_t prgKiB, std::size_t chrKiB, uint32_t targetCrc) {
    cartrige::RomData rom;
    rom.header.flags6 = 0x50;
    rom.header.flags7 = 0x40; // Mapper 69
    rom.header.romSize = static_cast<uint8_t>(prgKiB / 16);
    rom.header.chRomSize = static_cast<uint8_t>(chrKiB / 8);
    rom.progRomData.assign(prgKiB * 1024, '\0');
    for (std::size_t i = 0; i < rom.progRomData.size(); ++i) rom.progRomData[i] = static_cast<char>(i / 8192);
    rom.charRomData.assign(chrKiB * 1024, '\x5a');
    forceCrc(rom.charRomData, crc32(rom.progRomData), targetCrc);
    return rom;
}

bool contains(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }
} // namespace

TEST_SUIT_BEGIN(BoardProfile)

TEST_CASE("CRC32 matches zlib and chains PRG then CHR") {
    EXPECT_EQ(crc32("123456789"), 0xcbf43926u);
    EXPECT_EQ(crc32(""), 0u);
    EXPECT_EQ(crc32("6789", crc32("12345")), 0xcbf43926u);
    cartrige::RomData rom;
    rom.progRomData = "12345";
    rom.charRomData = "6789";
    EXPECT_EQ(prgChrCrc32(rom), 0xcbf43926u);
}

TEST_CASE("Forced Batman hash selects FME-7 NTSC with 8 KiB work RAM") {
    auto rom = syntheticDump(128, 256, batmanCrc);
    EXPECT_EQ(prgChrCrc32(rom), batmanCrc);
    const auto profile = selectBoardProfile(rom);
    EXPECT_TRUE(profile.type == BoardType::Fme7);
    EXPECT_TRUE(profile.region == Region::Ntsc);
    EXPECT_EQ(profile.prgRamSize, 8192u);
    EXPECT_TRUE(!profile.battery);
    EXPECT_TRUE(profile.source == ProfileSource::KnownDump);
    const auto line = describeBoard(profile, rom);
    EXPECT_TRUE(contains(line, "board=fme7"));
    EXPECT_TRUE(contains(line, "Batman"));
    EXPECT_TRUE(contains(line, "region=ntsc"));
    EXPECT_TRUE(contains(line, "prg-banks=16x8KiB chr-banks=256x1KiB"));
    EXPECT_TRUE(contains(line, "prg-ram=8KiB battery=no crc32=03EC46AF"));

    Cartridge cartridge(std::move(rom));
    EXPECT_TRUE(cartridge.profile()->region == Region::Ntsc);
    cartridge.write(0x8000, 0x8);
    cartridge.write(0xa000, 0xc0);
    cartridge.write(0x6123, 0x42);
    EXPECT_EQ(cartridge.peek(0x6123).value(), 0x42);
    EXPECT_EQ(cartridge.peek(0xe000).value(), 15); // Last 8 KiB PRG bank.
}

TEST_CASE("Forced European Batman hash selects FME-7 PAL with 8 KiB work RAM") {
    auto rom = syntheticDump(128, 256, batmanEuropeCrc);
    rom.header.flags7 = 0x48; // NES 2.0 like the real dump; the known hash decides.
    const auto profile = selectBoardProfile(rom);
    EXPECT_TRUE(profile.type == BoardType::Fme7);
    EXPECT_TRUE(profile.region == Region::Pal);
    EXPECT_EQ(profile.prgRamSize, 8192u);
    EXPECT_TRUE(!profile.battery);
    EXPECT_TRUE(profile.source == ProfileSource::KnownDump);
    EXPECT_TRUE(contains(describeBoard(profile, rom), "Batman: Return of the Joker (Europe)"));
}

TEST_CASE("Forced Mr Gimmick hash selects FME-7 PAL without work RAM") {
    auto rom = syntheticDump(256, 128, gimmickCrc);
    EXPECT_EQ(prgChrCrc32(rom), gimmickCrc);
    const auto profile = selectBoardProfile(rom);
    EXPECT_TRUE(profile.type == BoardType::Fme7);
    EXPECT_TRUE(profile.region == Region::Pal);
    EXPECT_EQ(profile.prgRamSize, 0u);
    EXPECT_TRUE(profile.source == ProfileSource::KnownDump);
    const auto batman = *knownBoardProfile(batmanCrc);
    EXPECT_TRUE(batman.region != profile.region);
    EXPECT_NE(batman.prgRamSize, profile.prgRamSize);
    const auto line = describeBoard(profile, rom);
    EXPECT_TRUE(contains(line, "region=pal"));
    EXPECT_TRUE(contains(line, "prg-banks=32x8KiB chr-banks=128x1KiB"));
    EXPECT_TRUE(contains(line, "prg-ram=0KiB"));

    Cartridge cartridge(std::move(rom));
    cartridge.write(0x8000, 0x8);
    cartridge.write(0xa000, 0xc0);
    cartridge.write(0x6000, 0x42);
    EXPECT_TRUE(!cartridge.peek(0x6000)); // No RAM on NES-JLROM: open bus.
    EXPECT_EQ(cartridge.peek(0xffff).value(), 31);
}

TEST_CASE("Unknown mapper 69 dump requires an explicit profile, never a silent guess") {
    auto rom = syntheticDump(128, 128, 0x12345678u);
    bool caught = false;
    try {
        (void)selectBoardProfile(rom);
    } catch (const UnknownBoardError &error) {
        caught = true;
        const std::string message = error.what();
        EXPECT_TRUE(contains(message, "12345678"));
        EXPECT_TRUE(contains(message, "fme7|5b"));
        EXPECT_TRUE(contains(message, "ntsc|pal"));
    }
    EXPECT_TRUE(caught);
    EXPECT_THROW(Cartridge{rom}, UnknownBoardError);

    const ExplicitProfile manual{BoardType::Fme7, Region::Pal, 0, false};
    const auto profile = selectBoardProfile(rom, manual);
    EXPECT_TRUE(profile.source == ProfileSource::Explicit);
    EXPECT_TRUE(profile.region == Region::Pal);
    Cartridge cartridge(rom, manual);
    EXPECT_TRUE(cartridge.profile()->type == BoardType::Fme7);
    EXPECT_EQ(cartridge.profile()->prgRamSize, 0u);
    EXPECT_TRUE(contains(describeBoard(*cartridge.profile(), cartridge.rom()), "explicit"));
}

TEST_CASE("Explicit 5B builds an FME-7 with expansion audio; Gimmick! (Japan) is a known 5B dump") {
    auto rom = syntheticDump(128, 128, 0x12345678u);
    const ExplicitProfile manual{BoardType::Sunsoft5b, Region::Ntsc, 8192, false};
    EXPECT_TRUE(selectBoardProfile(rom, manual).type == BoardType::Sunsoft5b);
    const Cartridge cartridge(rom, manual);
    EXPECT_TRUE(cartridge.hasExpansionAudio());
    const Cartridge plain(syntheticDump(128, 128, 0x12345678u), ExplicitProfile{BoardType::Fme7, Region::Ntsc});
    EXPECT_TRUE(!plain.hasExpansionAudio());
    const auto japan = knownBoardProfile(0x0d65e7c7u);
    EXPECT_TRUE(japan && japan->type == BoardType::Sunsoft5b && japan->region == Region::Ntsc);
}

TEST_CASE("Known hash with a mismatched header split is an error, not a profile") {
    auto rom = syntheticDump(256, 128, batmanCrc); // Batman's CRC, Gimmick's layout.
    EXPECT_THROW(selectBoardProfile(rom), std::runtime_error);
}

TEST_CASE("NROM keeps its header profile and mismatched or unsupported mappers fail") {
    cartrige::RomData nrom;
    nrom.progRomData.assign(16384, 0);
    const auto profile = selectBoardProfile(nrom);
    EXPECT_TRUE(profile.type == BoardType::Nrom);
    EXPECT_TRUE(profile.source == ProfileSource::Header);
    EXPECT_EQ(profile.prgRamSize, 8192u);
    EXPECT_THROW(selectBoardProfile(nrom, ExplicitProfile{BoardType::Fme7, Region::Ntsc}), std::runtime_error);
    auto mapper69 = syntheticDump(128, 128, 0x1u);
    EXPECT_THROW(selectBoardProfile(mapper69, ExplicitProfile{BoardType::Nrom, Region::Ntsc}), std::runtime_error);
    auto mapper6 = nrom;
    mapper6.header.flags6 = 0x60; // Mapper 6: not implemented.
    EXPECT_THROW(selectBoardProfile(mapper6), std::runtime_error);
}

TEST_CASE("NES 2.0 header supplies region and RAM for an explicit board but never the board type") {
    auto rom = syntheticDump(128, 128, 0x12345678u);
    rom.header.flags7 = 0x48; // NES 2.0, mapper 69
    rom.header.reserved[4] = 1; // PAL
    bool caught = false;
    try {
        (void)selectBoardProfile(rom);
    } catch (const UnknownBoardError &error) {
        caught = true;
        EXPECT_TRUE(contains(error.what(), "region pal from the NES 2.0 header"));
    }
    EXPECT_TRUE(caught);
    auto profile = selectBoardProfile(rom, ExplicitProfile{BoardType::Fme7});
    EXPECT_TRUE(profile.region == Region::Pal);
    EXPECT_EQ(profile.prgRamSize, 0u);
    EXPECT_TRUE(!profile.battery);
    EXPECT_TRUE(contains(describeBoard(profile, rom), "header=nes2 mapper=69.0 timing=pal"));

    rom.header.reserved[2] = 0x70; // 8 KiB battery-backed PRG-NVRAM
    profile = selectBoardProfile(rom, ExplicitProfile{BoardType::Fme7, Region::Ntsc});
    EXPECT_TRUE(profile.region == Region::Ntsc); // Explicit region wins over the header.
    EXPECT_EQ(profile.prgRamSize, 8192u);
    EXPECT_TRUE(profile.battery);

    rom.header.reserved[4] = 2; // Multi-region: not a usable hint.
    EXPECT_THROW(selectBoardProfile(rom, ExplicitProfile{BoardType::Fme7}), std::runtime_error);
    rom.header.reserved[4] = 3; // Dendy
    EXPECT_THROW(selectBoardProfile(rom, ExplicitProfile{BoardType::Fme7}), std::runtime_error);
    auto ines1 = syntheticDump(128, 128, 0x12345678u);
    EXPECT_THROW(selectBoardProfile(ines1, ExplicitProfile{BoardType::Fme7}), std::runtime_error);
    EXPECT_TRUE(contains(describeBoard(selectBoardProfile(ines1, ExplicitProfile{BoardType::Fme7, Region::Ntsc}), ines1),
                         "header=ines1"));
}

TEST_CASE("A known hash wins over a contradicting NES 2.0 timing byte") {
    auto rom = syntheticDump(256, 128, gimmickCrc);
    rom.header.flags7 = 0x48;
    rom.header.reserved[4] = 0; // Claims NTSC
    rom.header.reserved[2] = 0x07; // Claims 8 KiB PRG-RAM
    const auto profile = selectBoardProfile(rom);
    EXPECT_TRUE(profile.source == ProfileSource::KnownDump);
    EXPECT_TRUE(profile.region == Region::Pal);
    EXPECT_EQ(profile.prgRamSize, 0u);
}

TEST_CASE("NROM takes PAL from an NES 2.0 header") {
    cartrige::RomData nrom;
    nrom.progRomData.assign(16384, 0);
    nrom.header.flags7 = 0x08;
    nrom.header.reserved[4] = 1;
    EXPECT_TRUE(selectBoardProfile(nrom).region == Region::Pal);
}

TEST_CASE("Profile names parse for CLI and web selection") {
    EXPECT_TRUE(parseBoardType("fme7") == BoardType::Fme7);
    EXPECT_TRUE(parseBoardType("5b") == BoardType::Sunsoft5b);
    EXPECT_TRUE(parseBoardType("nrom") == BoardType::Nrom);
    EXPECT_TRUE(!parseBoardType("FME7"));
    EXPECT_TRUE(parseRegion("pal") == Region::Pal);
    EXPECT_TRUE(parseRegion("ntsc") == Region::Ntsc);
    EXPECT_TRUE(!parseRegion("dendy"));
    EXPECT_EQ(std::string(boardTypeName(BoardType::Sunsoft5b)), std::string("5b"));
    EXPECT_EQ(std::string(regionName(Region::Pal)), std::string("pal"));
}

TEST_CASE("Both European FME-7 games default to a PAL machine locked to the display") {
    // Batman (Europe) stage 1-2 counts a split chain in PAL cycles; on the
    // NTSC machine its last IRQ falls after the NMI and the bands alternate.
    EXPECT_TRUE(knownBoardProfile(0xba327fd9u)->presentation == PresentationHint::PalLocked);
    EXPECT_TRUE(knownBoardProfile(0xa713dd30u)->presentation == PresentationHint::PalLocked);
    EXPECT_TRUE(knownBoardProfile(0x03ec46afu)->presentation == PresentationHint::MachineRate);
}

TEST_CASE("Without a header region the file name decides, but a known dump wins over it") {
    // iNES 1.0 MMC3 with no region: the "(Europe)" name gives PAL and says so.
    cartrige::RomData mmc3;
    mmc3.header.flags6 = 0x40;
    mmc3.header.romSize = 2;
    mmc3.progRomData.assign(32 * 1024, 0);
    mmc3.charRomData.assign(8 * 1024, 0);
    EXPECT_TRUE(selectBoardProfile(mmc3).region == Region::Ntsc);
    mmc3.nameRegion = cartrige::NameRegion::Pal;
    const auto named = selectBoardProfile(mmc3);
    EXPECT_TRUE(named.region == Region::Pal);
    EXPECT_TRUE(named.regionFromName);
    EXPECT_TRUE(contains(describeBoard(named, mmc3), "region=pal (filename hint)"));
    // An NES 2.0 timing byte beats the name.
    mmc3.header.flags7 = 0x08; // NES 2.0, mapper 4.
    mmc3.header.reserved[4] = 0;
    EXPECT_TRUE(selectBoardProfile(mmc3).region == Region::Ntsc);
    EXPECT_TRUE(!selectBoardProfile(mmc3).regionFromName);

    // A known PAL dump stays PAL under a "(USA)" name, and Super Mario Bros. 3
    // (Europe) is known even without a name.
    auto smb3 = syntheticDump(256, 128, 0x1ed5c801u);
    smb3.header.flags6 = 0x40;
    smb3.header.flags7 = 0x00;
    smb3.nameRegion = cartrige::NameRegion::Ntsc;
    const auto known = selectBoardProfile(smb3);
    EXPECT_TRUE(known.source == ProfileSource::KnownDump);
    EXPECT_TRUE(known.region == Region::Pal);
    EXPECT_TRUE(!known.regionFromName);
    EXPECT_EQ(known.prgRamSize, 8u * 1024u);
    EXPECT_TRUE(!known.battery);
}

TEST_SUIT_END
