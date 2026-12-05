#pragma once

#include "loadnes.h"

#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// ROM files as people store them: a plain .nes file or a .zip with the .nes
// inside. Shared by matnes, matnes-check and the web page, so per-game choices,
// savestates and recordings all see the unpacked .nes bytes (same PRG+CHR CRC
// whether the game came zipped or not).
namespace matnes::romfile {

inline constexpr std::size_t maxRomSize = 8u << 20;      // Unpacked .nes.
inline constexpr std::size_t maxArchiveSize = 64u << 20; // Zip file read into memory.

// A zip holds several .nes files and none was named: the caller lets the
// player choose (web: a small chooser) or reports the list.
class ChoiceNeeded : public std::runtime_error {
public:
    ChoiceNeeded(const std::string &archive, std::vector<std::string> entries);
    const std::vector<std::string> &entries() const { return _entries; }
private:
    std::vector<std::string> _entries;
};

struct Unpacked {
    std::string bytes; // The .nes file.
    std::string entry; // Name inside the zip, empty for a plain file.
    // From the entry's name, else the file's (see regionFromName).
    cartrige::NameRegion nameRegion = cartrige::NameRegion::Unknown;
};

// Region tags in a No-Intro/GoodNES style name, in (...) or [...] groups of
// comma-separated words: Europe, E, PAL, Australia, Germany, France,
// Scandinavia, ... mean PAL; USA, Japan, U, J, NTSC, Canada mean NTSC. Both
// kinds (e.g. "(USA, Europe)", "(World)") or none give Unknown.
cartrige::NameRegion regionFromName(std::string_view name);

// .nes entries of a zip in archive order (no folders, no __MACOSX/._ files).
std::vector<std::string> nesEntries(std::string_view zipBytes);

// Plain bytes are returned as they are. A zip gives its only .nes entry, or
// `entry` when named; several without a name throw ChoiceNeeded, none or a
// damaged/unsupported archive throw std::invalid_argument naming `fileName`.
Unpacked unpack(std::string bytes, std::string_view fileName, std::string_view entry = {});

// Reads a ROM reference from disk: FILE.nes, FILE.zip, or ARCHIVE.zip/ENTRY.nes
// to name one entry of a zip with several. Throws std::runtime_error.
std::string read(const std::filesystem::path &reference);
// The same, with the entry name and the name's region.
Unpacked readUnpacked(const std::filesystem::path &reference);

// Where files that belong to a ROM go (".slot1.mnss", ".1.mnr"): the reference
// itself, or for ARCHIVE.zip/ENTRY.nes the path ARCHIVE.zip.ENTRY.nes.
std::string sideFileBase(const std::filesystem::path &reference);

// True for an unpacked .nes that is a mapper 69 dump the profile table does
// not know (FME-7 or Sunsoft 5B, NTSC or PAL cannot be told from the file):
// the frontend asks the player and loads with an explicit profile.
bool needsBoardChoice(std::string_view nesBytes);

// True for names ending in .nes or .zip (any case): what the launcher lists.
bool isRomName(std::string_view name);

} // namespace matnes::romfile
