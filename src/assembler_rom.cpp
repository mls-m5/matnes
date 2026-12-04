#include "assembler_rom.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
std::string addressText(uint16_t address) {
    std::ostringstream text;
    text << '$' << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << address;
    return text.str();
}
void validateVector(const AssemblyImage &image, uint16_t address, const char *name, uint16_t start) {
    const auto low = image.bytes.find(address);
    const auto highAddress = static_cast<uint16_t>(address + 1u);
    const auto high = image.bytes.find(highAddress);
    if (low == image.bytes.end() || high == image.bytes.end()) {
        throw std::invalid_argument(std::string("missing explicit ") + name + " vector byte at " +
            addressText(low == image.bytes.end() ? address : highAddress));
    }
    const auto target = static_cast<uint16_t>(unsigned{low->second} | (unsigned{high->second} << 8));
    if (target < start || target >= 0xfffa) {
        throw std::invalid_argument(std::string(name) + " vector target " + addressText(target) + " outside code range " +
                                    addressText(start) + "..$FFF9");
    }
    if (!image.bytes.contains(target)) {
        throw std::invalid_argument(std::string(name) + " vector target " + addressText(target) + " has no explicitly emitted byte");
    }
}
}

cartrige::RomData buildNrom(const AssemblyImage &image, const NromLayout &layout) {
    if (layout.prgKiB != 16 && layout.prgKiB != 32) throw std::invalid_argument("NROM PRG size must be 16 or 32 KiB");
    const uint16_t start = nromPrgStart(layout);
    for (const auto &[address, value] : image.bytes) {
        (void)value;
        if (address < start) {
            throw std::invalid_argument("emitted address " + addressText(address) + " outside PRG window " +
                                        addressText(start) + "..$FFFF");
        }
    }
    validateVector(image, 0xfffa, "NMI", start);
    validateVector(image, 0xfffc, "reset", start);
    validateVector(image, 0xfffe, "IRQ/BRK", start);
    if (layout.chrData && !image.chr.empty()) {
        throw std::invalid_argument("CHR comes from both the CHR segment and a --chr file; choose one");
    }
    if (layout.chrData && layout.chrData->size() > cartrige::chRomUnits) {
        throw std::invalid_argument("CHR file has " + std::to_string(layout.chrData->size()) + " bytes; NROM holds 8192");
    }
    cartrige::RomData rom;
    rom.header.romSize = static_cast<uint8_t>(layout.prgKiB / 16);
    rom.header.flags6 = layout.verticalMirroring ? 1 : 0;
    rom.progRomData.assign(layout.prgKiB * 1024u, static_cast<char>(0xff));
    for (const auto &[address, value] : image.bytes) rom.progRomData.at(address - start) = static_cast<char>(value);
    if (layout.chrData || !image.chr.empty()) {
        rom.header.chRomSize = 1;
        rom.charRomData.assign(cartrige::chRomUnits, '\0');
        if (layout.chrData) std::copy(layout.chrData->begin(), layout.chrData->end(), rom.charRomData.begin());
        for (const auto &[address, value] : image.chr) rom.charRomData.at(address) = static_cast<char>(value);
    }
    return rom;
}

cartrige::RomData buildNromAssembly(const AssemblyImage &image) { return buildNrom(image, {}); }

cartrige::RomData assembleNrom(std::istream &input) {
    return buildNromAssembly(assembleProgram(input, nromAssemblyStart));
}
} // namespace matnes
