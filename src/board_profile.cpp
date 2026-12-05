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
// Presentation: both European games count their FME-7 IRQ splits in PAL CPU
// cycles, so they default to a PAL machine locked to the display. Mr.
// Gimmick's status bar breaks on an NTSC machine (D3 pass). Batman's stage
// 1-2 arms a third, resetting IRQ at line 165 with $28C0 cycles: on PAL it
// fires at line ~222, on NTSC at ~257, after the NMI has reloaded the
// counter, so the split chain only runs every other picture and the
// parallax bands double up. The USA Batman is the 60 Hz choice.
// Mega Man 2 (Europe and USA): MMC1 with 256 KiB PRG and 8 KiB CHR-RAM; the
// CRCs are of the owner's dumps (iNES 1.0 headers, so Europe needs the entry
// for its PAL timing). 8 KiB work RAM as the MMC1 default; the game ignores it.
// Gimmick! (Japan): Sunsoft 5B, NTSC, the owner's dump (nesdir.github.io/
// 0D65E7C7_Japan.html); 8 KiB work RAM assumed.
// Header-region-less European dumps and their USA counterparts, the owner's
// files, checked against NES Directory (nesdir.github.io/<CRC>_<region>.html):
// Super Mario Bros. 3 Europe 1ED5C801 (Germany, Scandinavia, Spain, UK) and
// USA 2E6301ED (NES-TSROM: 8 KiB WRAM, no battery); Blaster Master Europe
// 8106E694 (NES-SLROM, no WRAM); DuckTales Europe D029F841 / USA EFB09075 and
// Mega Man Europe 94476A70 / USA 6EE4BB0A (NES-UNROM). Super Mario Bros.
// D445F698 is shared by the Japan, USA and UK releases, so it has no entry.
constexpr std::array<KnownDump, 13> knownDumps = {{
    {0x03ec46afu, 69, 128 * 1024, 256 * 1024, BoardType::Fme7, Region::Ntsc, 8 * 1024, false,
     "Batman: Return of the Joker (USA), NES-BTR", PresentationHint::MachineRate},
    {0xba327fd9u, 69, 128 * 1024, 256 * 1024, BoardType::Fme7, Region::Pal, 8 * 1024, false,
     "Batman: Return of the Joker (Europe), NES-JSROM-01", PresentationHint::PalLocked},
    {0xa713dd30u, 69, 256 * 1024, 128 * 1024, BoardType::Fme7, Region::Pal, 0, false,
     "Mr. Gimmick (Scandinavia), NES-JLROM-01", PresentationHint::PalLocked},
    {0x0d65e7c7u, 69, 256 * 1024, 128 * 1024, BoardType::Sunsoft5b, Region::Ntsc, 8 * 1024, false,
     "Gimmick! (Japan), Sunsoft 5B", PresentationHint::MachineRate},
    {0xa6638cbau, 1, 256 * 1024, 0, BoardType::Mmc1, Region::Pal, 8 * 1024, false, "Mega Man 2 (Europe), MMC1",
     PresentationHint::MachineRate},
    {0x0fcfc04du, 1, 256 * 1024, 0, BoardType::Mmc1, Region::Ntsc, 8 * 1024, false, "Mega Man 2 (USA), MMC1",
     PresentationHint::MachineRate},
    {0x1ed5c801u, 4, 256 * 1024, 128 * 1024, BoardType::Mmc3, Region::Pal, 8 * 1024, false,
     "Super Mario Bros. 3 (Europe), NES-TSROM", PresentationHint::MachineRate},
    {0x2e6301edu, 4, 256 * 1024, 128 * 1024, BoardType::Mmc3, Region::Ntsc, 8 * 1024, false,
     "Super Mario Bros. 3 (USA), NES-TSROM", PresentationHint::MachineRate},
    {0x8106e694u, 1, 128 * 1024, 128 * 1024, BoardType::Mmc1, Region::Pal, 0, false,
     "Blaster Master (Europe), NES-SLROM", PresentationHint::MachineRate},
    {0xd029f841u, 2, 128 * 1024, 0, BoardType::Uxrom, Region::Pal, 0, false, "DuckTales (Europe), NES-UNROM",
     PresentationHint::MachineRate},
    {0xefb09075u, 2, 128 * 1024, 0, BoardType::Uxrom, Region::Ntsc, 0, false, "DuckTales (USA), NES-UNROM",
     PresentationHint::MachineRate},
    {0x94476a70u, 2, 128 * 1024, 0, BoardType::Uxrom, Region::Pal, 0, false, "Mega Man (Europe), NES-UNROM",
     PresentationHint::MachineRate},
    {0x6ee4bb0au, 2, 128 * 1024, 0, BoardType::Uxrom, Region::Ntsc, 0, false, "Mega Man (USA), NES-UNROM",
     PresentationHint::MachineRate},
}};

std::string hex8(uint32_t value) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0') << std::setw(8) << value;
    return out.str();
}

// Header-only boards: everything but the mapper 69 pair (FME-7 or 5B).
std::optional<BoardType> headerBoard(unsigned mapper) {
    switch (mapper) {
    case 0: return BoardType::Nrom;
    case 1: return BoardType::Mmc1;
    case 2: return BoardType::Uxrom;
    case 3: return BoardType::Cnrom;
    case 4: return BoardType::Mmc3;
    case 5: return BoardType::Mmc5;
    case 7: return BoardType::Axrom;
    case 9: return BoardType::Mmc2;
    case 10: return BoardType::Mmc4;
    case 11: return BoardType::ColorDreams;
    case 21: case 22: case 23: case 25: return BoardType::Vrc24;
    case 28: return BoardType::Action53;
    case 34: return BoardType::Mapper34;
    case 66: return BoardType::Gxrom;
    case 71: return BoardType::Camerica;
    default: return std::nullopt;
    }
}

// Boards with no $6000 RAM of their own (NINA-001's RAM is part of the board).
bool boardWithoutWorkRam(BoardType type) {
    switch (type) {
    case BoardType::Uxrom: case BoardType::Cnrom: case BoardType::Axrom: case BoardType::Mmc2:
    case BoardType::ColorDreams: case BoardType::Mapper34: case BoardType::Gxrom: case BoardType::Camerica:
    case BoardType::Action53:
        return true;
    default: return false;
    }
}

// Work RAM for a header-identified board: the NES 2.0 sizes, else 8 KiB on
// NROM (diagnostic RAM), MMC1 and MMC3, none on the discrete boards.
std::size_t headerPrgRam(BoardType type, const cartrige::RomData &rom) {
    if (type == BoardType::Nrom) return 8 * 1024; // Unchanged NROM behaviour.
    if (rom.header.isNes2()) return rom.header.prgRamSize() + rom.header.prgNvramSize();
    switch (type) {
    case BoardType::Nrom: case BoardType::Mmc1: case BoardType::Mmc3: case BoardType::Mmc4: case BoardType::Vrc24:
        return 8 * 1024;
    case BoardType::Mmc5: return 64 * 1024; // iNES 1.0 cannot say; 64 KiB covers every board.
    default: return 0; // NINA-001's 8 KiB is part of the board itself.
    }
}
} // namespace

unsigned boardMapperNumber(BoardType type) {
    switch (type) {
    case BoardType::Nrom: return 0;
    case BoardType::Mmc1: return 1;
    case BoardType::Uxrom: return 2;
    case BoardType::Cnrom: return 3;
    case BoardType::Mmc3: return 4;
    case BoardType::Axrom: return 7;
    case BoardType::Fme7: case BoardType::Sunsoft5b: return 69;
    case BoardType::Mmc2: return 9;
    case BoardType::Mmc4: return 10;
    case BoardType::ColorDreams: return 11;
    case BoardType::Mapper34: return 34;
    case BoardType::Gxrom: return 66;
    case BoardType::Camerica: return 71;
    case BoardType::Vrc24: return 21;
    case BoardType::Mmc5: return 5;
    case BoardType::Action53: return 28;
    }
    return 0;
}

bool boardAcceptsMapper(BoardType type, unsigned mapper) {
    if (type == BoardType::Vrc24) return mapper == 21 || mapper == 22 || mapper == 23 || mapper == 25;
    return boardMapperNumber(type) == mapper;
}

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
    if (mapper != 69 && !headerBoard(mapper)) {
        throw std::runtime_error("Unsupported mapper " + std::to_string(mapper) +
                                 "; implemented: 0, 1, 2, 3, 4, 5, 7, 9, 10, 11, 21, 22, 23, 25, 28, 34, 66, 69 and 71 "
                                 "(see docs/mappers.md)");
    }
    if (chosen) {
        if (!boardAcceptsMapper(chosen->type, mapper)) {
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
                                : boardWithoutWorkRam(chosen->type) ? 0
                                                                    : 8 * 1024;
        const bool battery = chosen->battery ? *chosen->battery
                             : header.isNes2()  ? header.prgNvramSize() != 0
                                                : (header.flags6 & 0x02u) != 0;
        return BoardProfile{chosen->type, *region, ram, battery, ProfileSource::Explicit, "explicit profile"};
    }
    const uint32_t crc = prgChrCrc32(rom);
    if (mapper != 69) {
        const BoardType type = *headerBoard(mapper);
        if (const auto known = knownBoardProfile(crc); known && known->type == type) return *known;
        // The NES 2.0 header's region; iNES 1.0 has none, so the file name's
        // "(Europe)"/"(USA)" tag decides, and NTSC without one.
        const bool battery = type == BoardType::Nrom ? false
                             : rom.header.isNes2() ? rom.header.prgNvramSize() != 0
                                                   : (rom.header.flags6 & 0x02u) != 0;
        BoardProfile profile{type, Region::Ntsc, headerPrgRam(type, rom), battery, ProfileSource::Header,
                             type == BoardType::Nrom ? "NROM" : boardTypeName(type)};
        if (const auto region = headerRegion(rom)) {
            profile.region = *region;
        } else if (rom.nameRegion != cartrige::NameRegion::Unknown) {
            profile.region = rom.nameRegion == cartrige::NameRegion::Pal ? Region::Pal : Region::Ntsc;
            profile.regionFromName = true;
        }
        return profile;
    }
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
    if (text == "mmc1") return BoardType::Mmc1;
    if (text == "uxrom") return BoardType::Uxrom;
    if (text == "cnrom") return BoardType::Cnrom;
    if (text == "axrom") return BoardType::Axrom;
    if (text == "mmc3") return BoardType::Mmc3;
    if (text == "mmc2") return BoardType::Mmc2;
    if (text == "mmc4") return BoardType::Mmc4;
    if (text == "colordreams") return BoardType::ColorDreams;
    if (text == "bnrom") return BoardType::Mapper34;
    if (text == "gxrom") return BoardType::Gxrom;
    if (text == "camerica") return BoardType::Camerica;
    if (text == "vrc") return BoardType::Vrc24;
    if (text == "mmc5") return BoardType::Mmc5;
    if (text == "action53") return BoardType::Action53;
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
    case BoardType::Mmc1: return "mmc1";
    case BoardType::Uxrom: return "uxrom";
    case BoardType::Cnrom: return "cnrom";
    case BoardType::Axrom: return "axrom";
    case BoardType::Mmc3: return "mmc3";
    case BoardType::Mmc2: return "mmc2";
    case BoardType::Mmc4: return "mmc4";
    case BoardType::ColorDreams: return "colordreams";
    case BoardType::Mapper34: return "bnrom";
    case BoardType::Gxrom: return "gxrom";
    case BoardType::Camerica: return "camerica";
    case BoardType::Vrc24: return "vrc";
    case BoardType::Mmc5: return "mmc5";
    case BoardType::Action53: return "action53";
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
        << ") region=" << regionName(profile.region) << (profile.regionFromName ? " (filename hint)" : "");
    if (profile.type != BoardType::Fme7 && profile.type != BoardType::Sunsoft5b) {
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
