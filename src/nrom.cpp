#include "nrom.h"

#include <stdexcept>
#include <utility>

namespace matnes {

NromMachine::NromMachine(cartrige::RomData rom)
    : _prg(std::move(rom.progRomData)) {
    if (rom.header.mapper() != 0) {
        throw std::runtime_error("Unsupported mapper " +
                                 std::to_string(rom.header.mapper()) +
                                 "; only mapper 0 (NROM) is implemented");
    }
    if (_prg.size() != cartrige::romUnits && _prg.size() != 2 * cartrige::romUnits) {
        throw std::runtime_error("NROM requires 16 or 32 KiB of PRG data");
    }
    if (!rom.trainerData.empty()) {
        throw std::runtime_error("NROM trainers are not supported yet");
    }
    _cpu.connect(*this);
    _cpu.start();
}

void NromMachine::tick() {
    _cpu.tick();
}

bool NromMachine::write(uint16_t address, uint8_t value) {
    if (address >= 0x6000 && address < 0x8000) {
        _prgRam[address - 0x6000] = value;
        return true;
    }
    return address >= 0x8000; // PRG ROM is read-only.
}

std::optional<uint8_t> NromMachine::read(uint16_t address) {
    return peek(address);
}

std::optional<uint8_t> NromMachine::peek(uint16_t address) const {
    if (address >= 0x6000 && address < 0x8000) return _prgRam[address - 0x6000];
    if (address < 0x8000) {
        return std::nullopt;
    }
    return static_cast<uint8_t>(_prg[(address - 0x8000) % _prg.size()]);
}

} // namespace matnes
