#include "assembler_rom.h"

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
void validateVector(const AssemblyImage &image, uint16_t address, const char *name) {
    const auto low = image.bytes.find(address);
    const auto highAddress = static_cast<uint16_t>(address + 1u);
    const auto high = image.bytes.find(highAddress);
    if (low == image.bytes.end() || high == image.bytes.end()) {
        throw std::invalid_argument(std::string("missing explicit ") + name + " vector byte at " +
            addressText(low == image.bytes.end() ? address : highAddress));
    }
    const auto target = static_cast<uint16_t>(unsigned{low->second} | (unsigned{high->second} << 8));
    if (!nromAssemblyOffset(target) || target >= 0xfffa) {
        throw std::invalid_argument(std::string(name) + " vector target " + addressText(target) + " outside code range $C000..$FFF9");
    }
    if (!image.bytes.contains(target)) {
        throw std::invalid_argument(std::string(name) + " vector target " + addressText(target) + " has no explicitly emitted byte");
    }
}
}

cartrige::RomData buildNromAssembly(const AssemblyImage &image) {
    for (const auto &[address, value] : image.bytes) {
        (void)value;
        if (!nromAssemblyOffset(address)) {
            throw std::invalid_argument("emitted address " + addressText(address) + " outside PRG window $C000..$FFFF");
        }
    }
    validateVector(image, 0xfffa, "NMI");
    validateVector(image, 0xfffc, "reset");
    validateVector(image, 0xfffe, "IRQ/BRK");
    cartrige::RomData rom;
    rom.header.romSize = 1;
    rom.header.chRomSize = 0;
    rom.progRomData.assign(cartrige::romUnits, static_cast<char>(0xff));
    for (const auto &[address, value] : image.bytes) {
        rom.progRomData.at(*nromAssemblyOffset(address)) = static_cast<char>(value);
    }
    return rom;
}

cartrige::RomData assembleNrom(std::istream &input) {
    return buildNromAssembly(assembleProgram(input, nromAssemblyStart));
}
} // namespace matnes
