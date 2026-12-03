#include "loadnes.h"

#include <cstring>
#include <fstream>
#include <stdexcept>

namespace matnes::cartrige {
namespace {

constexpr char magic[] = {'N', 'E', 'S', '\x1a'};
constexpr auto trainerSize = 512;
static_assert(sizeof(RomData::Header) == 16);

void readSection(std::istream &stream, std::string &section, std::size_t size,
                 const char *name) {
    section.resize(size);
    if (size && !stream.read(section.data(), size)) {
        throw std::runtime_error(std::string("Truncated iNES ") + name);
    }
}

} // namespace

RomData loadRom(std::istream &stream) {
    RomData data;
    if (!stream.read(reinterpret_cast<char *>(&data.header), sizeof(data.header)) ||
        std::memcmp(data.header.startBytes, magic, sizeof(magic)) != 0) {
        throw std::runtime_error("Invalid iNES header (expected a .nes file)");
    }
    if ((data.header.flags7 & 0x0c) == 0x08) {
        throw std::runtime_error("NES 2.0 is not supported yet; expected iNES 1.0");
    }
    if (!data.header.romSize) {
        throw std::runtime_error("iNES ROM has no PRG data");
    }

    if (data.header.flags6 & 0x04) {
        readSection(stream, data.trainerData, trainerSize, "trainer");
    }
    readSection(stream, data.progRomData, data.header.getProgRomSize(), "PRG data");
    readSection(stream, data.charRomData, data.header.chRomSize * chRomUnits,
                "CHR data");
    return data;
}

RomData loadRom(std::filesystem::path path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(path.string() + " could not be opened");
    }
    return loadRom(file);
}

bool saveRom(const RomData &rom, std::filesystem::path path) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(path.string() + " could not be saved");
    }
    return saveRom(rom, file);
}

bool saveRom(const RomData &rom, std::ostream &stream) {
    const auto prgSize = rom.progRomData.size();
    const auto chrSize = rom.charRomData.size();
    if (!prgSize || prgSize % romUnits || prgSize / romUnits > 255 ||
        chrSize % chRomUnits || chrSize / chRomUnits > 255 ||
        (!rom.trainerData.empty() && rom.trainerData.size() != trainerSize) ||
        (rom.header.flags7 & 0x0c) == 0x08) {
        return false;
    }

    auto header = rom.header;
    std::memcpy(header.startBytes, magic, sizeof(magic));
    header.romSize = prgSize / romUnits;
    header.chRomSize = chrSize / chRomUnits;
    header.flags6 = (header.flags6 & ~0x04) | (rom.trainerData.empty() ? 0 : 0x04);
    stream.write(reinterpret_cast<const char *>(&header), sizeof(header));
    stream.write(rom.trainerData.data(), rom.trainerData.size());
    stream.write(rom.progRomData.data(), prgSize);
    stream.write(rom.charRomData.data(), chrSize);
    return static_cast<bool>(stream);
}

} // namespace matnes::cartrige
