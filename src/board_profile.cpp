#include "board_profile.h"

#include <array>
#include <iomanip>
#include <sstream>

namespace matnes {
namespace {
constexpr std::array<uint32_t, 256> makeCrcTable() {
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t value = i;
        for (int bit = 0; bit < 8; ++bit) value = (value & 1u) ? (value >> 1) ^ 0xedb88320u : value >> 1;
        table[i] = value;
    }
    return table;
}
constexpr auto crcTable = makeCrcTable();

struct KnownDump {
    uint32_t crc;
    unsigned mapper;
    std::size_t prgSize;
    std::size_t chrSize;
    BoardType type;
    Region region;
    std::size_t prgRamSize;
    bool battery;
    const char *name;
    PresentationHint presentation;
};

// Reference releases from docs/sunsoft-roadmap.md; board data from NES Directory
// (nesdir.github.io/03EC46AF_USA.html, nesdir.github.io/A713DD30_Scandinavia.html).
// Batman USA uses NES-BTR with 8 KiB WRAM; the European Batman (NES-48-NOE/
// SCN/ESP, nesdir.github.io/BA327FD9_Germany.html) uses NES-JSROM-01 with
// 8 KiB WRAM; Mr. Gimmick (NES-G8-SCN) uses NES-JLROM-01, which lists no
// WRAM. None of the boards has a battery.
// Presentation (D3 pass): European Batman works on an NTSC machine; Mr.
// Gimmick's FME-7 IRQ splits are counted for PAL, so it stays a PAL machine
// locked to the display.
constexpr std::array<KnownDump, 3> knownDumps = {{
    {0x03ec46afu, 69, 128 * 1024, 256 * 1024, BoardType::Fme7, Region::Ntsc, 8 * 1024, false,
     "Batman: Return of the Joker (USA), NES-BTR", PresentationHint::MachineRate},
    {0xba327fd9u, 69, 128 * 1024, 256 * 1024, BoardType::Fme7, Region::Pal, 8 * 1024, false,
     "Batman: Return of the Joker (Europe), NES-JSROM-01", PresentationHint::NtscMachine},
    {0xa713dd30u, 69, 256 * 1024, 128 * 1024, BoardType::Fme7, Region::Pal, 0, false,
     "Mr. Gimmick (Scandinavia), NES-JLROM-01", PresentationHint::PalLocked},
}};

std::string hex8(uint32_t value) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0') << std::setw(8) << value;
    return out.str();
}

unsigned expectedMapper(BoardType type) { return type == BoardType::Nrom ? 0u : 69u; }
} // namespace

uint32_t crc32(std::string_view bytes, uint32_t previous) {
    uint32_t crc = ~previous;
    for (const char c : bytes) crc = (crc >> 8) ^ crcTable[(crc ^ static_cast<uint8_t>(c)) & 0xffu];
    return ~crc;
}

uint32_t prgChrCrc32(const cartrige::RomData &rom) { return crc32(rom.charRomData, crc32(rom.progRomData)); }

std::optional<BoardProfile> knownBoardProfile(uint32_t prgChrCrc) {
    for (const auto &dump : knownDumps) {
        if (dump.crc == prgChrCrc) {
            return BoardProfile{dump.type, dump.region, dump.prgRamSize, dump.battery, ProfileSource::KnownDump, dump.name,
                                dump.presentation};
        }
    }
    return std::nullopt;
}

BoardProfile selectBoardProfile(const cartrige::RomData &rom, const std::optional<ExplicitProfile> &chosen) {
    const unsigned mapper = rom.header.mapper();
    if (mapper != 0 && mapper != 69) {
        throw std::runtime_error("Unsupported mapper " + std::to_string(mapper) +
                                 "; only mappers 0 (NROM) and 69 (FME-7) are implemented");
    }
    if (chosen) {
        if (expectedMapper(chosen->type) != mapper) {
            throw std::runtime_error(std::string("Board profile ") + boardTypeName(chosen->type) +
                                     " does not match iNES mapper " + std::to_string(mapper));
        }
        const auto region = chosen->region ? chosen->region : headerRegion(rom);
        if (!region) {
            throw std::runtime_error("No region for the explicit profile: the header declares no NTSC/PAL timing; "
                                     "choose region ntsc|pal");
        }
        const auto &header = rom.header;
        const std::size_t ram = chosen->prgRamSize ? *chosen->prgRamSize
                                : header.isNes2()   ? header.prgRamSize() + header.prgNvramSize()
                                                    : 8 * 1024;
        const bool battery = chosen->battery ? *chosen->battery
                             : header.isNes2()  ? header.prgNvramSize() != 0
                                                : (header.flags6 & 0x02u) != 0;
        return BoardProfile{chosen->type, *region, ram, battery, ProfileSource::Explicit, "explicit profile"};
    }
    if (mapper == 0) {
        // Keeps the existing NROM behaviour: 8 KiB diagnostic work RAM, NTSC
        // unless an NES 2.0 header declares PAL.
        return BoardProfile{BoardType::Nrom, headerRegion(rom).value_or(Region::Ntsc), 8 * 1024, false,
                            ProfileSource::Header, "NROM"};
    }
    const uint32_t crc = prgChrCrc32(rom);
    for (const auto &dump : knownDumps) {
        if (dump.crc != crc) continue;
        if (dump.mapper != mapper || dump.prgSize != rom.progRomData.size() || dump.chrSize != rom.charRomData.size()) {
            throw std::runtime_error("PRG+CHR CRC32 " + hex8(crc) + " matches " + dump.name +
                                     " but the header's mapper or PRG/CHR split does not; fix the header");
        }
        return *knownBoardProfile(crc);
    }
    throw UnknownBoardError(
        "Unknown mapper 69 dump (PRG+CHR CRC32 " + hex8(crc) + ", PRG " +
        std::to_string(rom.progRomData.size() / 1024) + " KiB, CHR " + std::to_string(rom.charRomData.size() / 1024) +
        " KiB). iNES mapper 69 cannot tell Sunsoft FME-7 from 5B; choose an explicit profile: board fme7|5b" +
        (headerRegion(rom) ? std::string(" (region ") + regionName(*headerRegion(rom)) + " from the NES 2.0 header)"
                           : std::string(" and region ntsc|pal")));
}

std::optional<Region> headerRegion(const cartrige::RomData &rom) {
    const auto timing = rom.header.timing();
    if (timing == cartrige::HeaderTiming::Ntsc) return Region::Ntsc;
    if (timing == cartrige::HeaderTiming::Pal) return Region::Pal;
    return std::nullopt; // Multi-region and Dendy need an explicit choice.
}

std::optional<BoardType> parseBoardType(std::string_view text) {
    if (text == "nrom") return BoardType::Nrom;
    if (text == "fme7") return BoardType::Fme7;
    if (text == "5b") return BoardType::Sunsoft5b;
    return std::nullopt;
}

std::optional<Region> parseRegion(std::string_view text) {
    if (text == "ntsc") return Region::Ntsc;
    if (text == "pal") return Region::Pal;
    return std::nullopt;
}

const char *boardTypeName(BoardType type) {
    switch (type) {
    case BoardType::Nrom: return "nrom";
    case BoardType::Fme7: return "fme7";
    case BoardType::Sunsoft5b: return "5b";
    }
    return "?";
}

const char *regionName(Region region) { return region == Region::Pal ? "pal" : "ntsc"; }

const char *profileSourceName(ProfileSource source) {
    switch (source) {
    case ProfileSource::Header: return "header";
    case ProfileSource::KnownDump: return "known dump";
    case ProfileSource::Explicit: return "explicit";
    }
    return "?";
}

std::string describeBoard(const BoardProfile &profile, const cartrige::RomData &rom) {
    std::ostringstream out;
    out << "board=" << boardTypeName(profile.type) << " (" << profile.name << ", " << profileSourceName(profile.source)
        << ") region=" << regionName(profile.region);
    if (profile.type == BoardType::Nrom) {
        out << " prg=" << rom.progRomData.size() / 1024 << "KiB chr=" << rom.charRomData.size() / 1024 << "KiB";
    } else {
        out << " prg-banks=" << rom.progRomData.size() / 8192 << "x8KiB chr-banks=" << rom.charRomData.size() / 1024
            << "x1KiB";
    }
    out << " prg-ram=" << profile.prgRamSize / 1024 << "KiB battery=" << (profile.battery ? "yes" : "no")
        << " crc32=" << hex8(prgChrCrc32(rom));
    if (rom.header.isNes2()) {
        static constexpr const char *timings[] = {"ntsc", "pal", "multi", "dendy"};
        out << " header=nes2 mapper=" << rom.header.mapper() << '.' << rom.header.submapper()
            << " timing=" << timings[static_cast<unsigned>(*rom.header.timing())];
    } else {
        out << " header=ines1";
    }
    return out.str();
}
} // namespace matnes
