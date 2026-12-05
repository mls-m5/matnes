#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>

namespace matnes::cartrige {

constexpr std::size_t romUnits = 16 * 1024;
constexpr std::size_t chRomUnits = 8 * 1024;

// NES 2.0 byte 12 timing. A hint for the machine profile, not a mapper property.
enum class HeaderTiming : uint8_t { Ntsc = 0, Pal = 1, Multi = 2, Dendy = 3 };

enum class NameRegion : uint8_t { Unknown, Ntsc, Pal };

struct RomData {
    // iNES 1.0 or NES 2.0 header, stored raw. Bytes 8..15 (`reserved`) are
    // only interpreted when isNes2(); iNES 1.0 dumps often carry junk there.
    struct Header {
        char startBytes[4] = {'N', 'E', 'S', '\x1a'};
        uint8_t romSize = 0;
        uint8_t chRomSize = 0;
        uint8_t flags6 = 0;
        uint8_t flags7 = 0;
        uint8_t reserved[8] = {};

        constexpr bool isNes2() const { return (flags7 & 0x0c) == 0x08; }

        // Size in bytes, including the NES 2.0 MSB nibble of byte 9. The
        // exponent-multiplier form (MSB nibble F) is rejected by loadRom.
        constexpr std::size_t getProgRomSize() const {
            const std::size_t msb = isNes2() ? (reserved[1] & 0x0fu) : 0u;
            return ((msb << 8) | romSize) * romUnits;
        }
        constexpr std::size_t getChrRomSize() const {
            const std::size_t msb = isNes2() ? (reserved[1] >> 4) : 0u;
            return ((msb << 8) | chRomSize) * chRomUnits;
        }

        constexpr unsigned mapper() const {
            const unsigned high = isNes2() ? (reserved[0] & 0x0fu) << 8 : 0u;
            return high | (flags7 & 0xf0) | (flags6 >> 4);
        }
        constexpr unsigned submapper() const { return isNes2() ? (reserved[0] >> 4) : 0u; }

        // NES 2.0 byte 10/11 shift counts: 0 means none, else 64 << shift bytes.
        static constexpr std::size_t shiftedSize(unsigned shift) { return shift == 0 ? 0 : std::size_t{64} << shift; }
        constexpr std::size_t prgRamSize() const { return isNes2() ? shiftedSize(reserved[2] & 0x0fu) : 0; }
        constexpr std::size_t prgNvramSize() const { return isNes2() ? shiftedSize(reserved[2] >> 4) : 0; }
        constexpr std::size_t chrRamSize() const { return isNes2() ? shiftedSize(reserved[3] & 0x0fu) : 0; }
        constexpr std::size_t chrNvramSize() const { return isNes2() ? shiftedSize(reserved[3] >> 4) : 0; }
        // Only NES 2.0 declares timing; iNES 1.0 gives no trustworthy region.
        constexpr std::optional<HeaderTiming> timing() const {
            if (!isNes2()) return std::nullopt;
            return static_cast<HeaderTiming>(reserved[4] & 3u);
        }
    };

    Header header;
    // Region named by the file ("Game (Europe).zip"), set by loaders that know
    // the name (see romfile::regionFromName). Only a fallback for headers
    // without a region; a known PRG+CHR CRC wins over it.
    NameRegion nameRegion = NameRegion::Unknown;
    std::string trainerData;
    std::string progRomData;
    std::string charRomData;
};

RomData loadRom(std::istream &stream);
RomData loadRom(std::filesystem::path);

bool saveRom(const RomData &rom, std::ostream &stream);
bool saveRom(const RomData &rom, std::filesystem::path);

} // namespace matnes::cartrige
