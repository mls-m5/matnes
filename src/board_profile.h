#pragma once

#include "loadnes.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace matnes {
// Board properties that the iNES 1.0 header cannot express. Only physical
// cartridge properties live here: never game-specific code paths.
enum class BoardType {
    Nrom, Fme7, Sunsoft5b, Mmc1, Uxrom, Cnrom, Axrom, Mmc3,
    Mmc2, Mmc4, ColorDreams, Mapper34, Gxrom, Camerica, Vrc24, Mmc5, Action53
};
// Region is data for the machine clock (B6); it does not select a mapper.
enum class Region { Ntsc, Pal };
enum class ProfileSource { Header, KnownDump, Explicit };

// Presentation default for a known release (roadmap F), not emulation code:
// how a frontend shows the game unless the user picks another mode.
enum class PresentationHint {
    MachineRate, // The profile's region at its own rate (NTSC games: 60 Hz).
    NtscMachine, // A PAL release that works on an NTSC machine at 60 Hz.
    PalLocked,   // PAL machine, one picture per display refresh (raster IRQs need PAL timing).
};

struct BoardProfile {
    BoardType type = BoardType::Nrom;
    Region region = Region::Ntsc;
    std::size_t prgRamSize = 0; // Bytes of $6000 work RAM on the board.
    bool battery = false;       // Reported only; no save file I/O yet.
    ProfileSource source = ProfileSource::Header;
    std::string name;           // Known board/release, or a short description.
    PresentationHint presentation = PresentationHint::MachineRate;
    bool regionFromName = false; // Region taken from the file name (no header region, unknown dump).
};

// A manual choice for dumps that cannot be identified (CLI/web selection).
// Unset fields come from an NES 2.0 header (timing byte 12, RAM shifts in
// byte 10); without one, region must be given and RAM defaults to 8 KiB.
struct ExplicitProfile {
    BoardType type = BoardType::Fme7;
    std::optional<Region> region;
    std::optional<std::size_t> prgRamSize;
    std::optional<bool> battery;
};

// Thrown when a mapper 69 dump is not a known reference board and no explicit
// profile was given: FME-7 and 5B share the mapper number and the header has no region.
class UnknownBoardError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// zlib-compatible CRC-32 (reflected 0xEDB88320); chain by passing the previous result.
uint32_t crc32(std::string_view bytes, uint32_t previous = 0);
// The identification hash used by the roadmap: PRG followed by CHR, no header.
uint32_t prgChrCrc32(const cartrige::RomData &rom);

std::optional<BoardProfile> knownBoardProfile(uint32_t prgChrCrc);
// NES 2.0 timing NTSC/PAL as a region hint; none for iNES 1.0, multi or Dendy.
std::optional<Region> headerRegion(const cartrige::RomData &rom);
BoardProfile selectBoardProfile(const cartrige::RomData &rom,
                                const std::optional<ExplicitProfile> &chosen = std::nullopt);

// nrom, fme7, 5b, mmc1, uxrom, cnrom, axrom, mmc3, mmc2, mmc4, colordreams,
// bnrom (mapper 34: BNROM or NINA-001), gxrom, camerica, vrc (21/22/23/25)
std::optional<BoardType> parseBoardType(std::string_view text);
// The iNES mapper number a board type is dumped as (Sunsoft 5B: 69, as FME-7;
// VRC2/4: 21, the first of its numbers).
unsigned boardMapperNumber(BoardType type);
// Whether a dump with this iNES mapper number can be that board.
bool boardAcceptsMapper(BoardType type, unsigned mapper);
std::optional<Region> parseRegion(std::string_view text);       // ntsc, pal
const char *boardTypeName(BoardType type);
const char *regionName(Region region);
const char *profileSourceName(ProfileSource source);
// One line for load reports: profile, source, region, bank counts, RAM, CRC.
std::string describeBoard(const BoardProfile &profile, const cartrige::RomData &rom);
} // namespace matnes
