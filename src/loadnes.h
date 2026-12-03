#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>

namespace matnes::cartrige {

constexpr std::size_t romUnits = 16 * 1024;
constexpr std::size_t chRomUnits = 8 * 1024;

struct RomData {
    // iNES 1.0 header. NES 2.0 is not supported yet.
    struct Header {
        char startBytes[4] = {'N', 'E', 'S', '\x1a'};
        uint8_t romSize = 0;
        uint8_t chRomSize = 0;
        uint8_t flags6 = 0;
        uint8_t flags7 = 0;
        uint8_t reserved[8] = {};

        constexpr std::size_t getProgRomSize() const {
            return romSize * romUnits;
        }

        constexpr unsigned mapper() const {
            return (flags7 & 0xf0) | (flags6 >> 4);
        }
    };

    Header header;
    std::string trainerData;
    std::string progRomData;
    std::string charRomData;
};

RomData loadRom(std::istream &stream);
RomData loadRom(std::filesystem::path);

bool saveRom(const RomData &rom, std::ostream &stream);
bool saveRom(const RomData &rom, std::filesystem::path);

} // namespace matnes::cartrige
