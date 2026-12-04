#include "mapper_mmc3.h"

#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
}

Mmc3Mapper::Mmc3Mapper(const cartrige::RomData &rom, std::size_t prgRamSize) : _rom(rom) {
    const auto prgSize = _rom.progRomData.size();
    if (prgSize < 2 * prgBankSize || prgSize % prgBankSize != 0) throw std::runtime_error("MMC3 requires PRG data in whole 8 KiB banks, at least 16 KiB");
    // Real TxROM boards stop at 512 KiB; the full 8-bit registers reach 2 MiB (homebrew "oversize").
    if (prgSize > 256 * prgBankSize) throw std::runtime_error("MMC3 addresses at most 2 MiB PRG");
    if (_rom.charRomData.size() % chrBankSize != 0) throw std::runtime_error("MMC3 requires CHR data in whole 1 KiB banks");
    if (_rom.charRomData.size() > 256 * chrBankSize) throw std::runtime_error("MMC3 addresses at most 256 KiB CHR");
    if (!_rom.trainerData.empty()) throw std::runtime_error("MMC3 trainers are not supported");
    if ((_rom.header.flags6 & 0x08u) != 0) throw std::runtime_error("MMC3 four-screen boards are not supported yet");
    _prgRam.assign(prgRamSize < 8 * 1024 ? prgRamSize : 8 * 1024, 0);
    _prgBanks = prgSize / prgBankSize;
    if (_rom.charRomData.empty()) _chrRam.assign(chrRamBytes(_rom), 0);
    _chrBanks = (_chrRam.empty() ? _rom.charRomData.size() : _chrRam.size()) / chrBankSize;
    _horizontal = (_rom.header.flags6 & 0x01u) == 0;
    updateBanks();
}

void Mmc3Mapper::updateBanks() {
    const auto prg = [this](std::size_t bank) { return (bank % _prgBanks) * prgBankSize; };
    const std::size_t secondLast = _prgBanks - 2;
    if ((_bankSelect & 0x40u) == 0) {
        _prgOffset = {prg(_registers[6]), prg(_registers[7]), prg(secondLast), prg(_prgBanks - 1)};
    } else {
        _prgOffset = {prg(secondLast), prg(_registers[7]), prg(_registers[6]), prg(_prgBanks - 1)};
    }
    const auto chr = [this](std::size_t bank) { return (bank % _chrBanks) * chrBankSize; };
    std::array<std::size_t, 8> slots{chr(_registers[0] & 0xfeu), chr(_registers[0] | 1u), chr(_registers[1] & 0xfeu),
                                     chr(_registers[1] | 1u),    chr(_registers[2]),        chr(_registers[3]),
                                     chr(_registers[4]),         chr(_registers[5])};
    if ((_bankSelect & 0x80u) != 0) { // Inversion: 1 KiB banks at $0000, 2 KiB at $1000.
        for (unsigned i = 0; i < 4; ++i) std::swap(slots[i], slots[i + 4]);
    }
    _chrOffset = slots;
}

bool Mmc3Mapper::write(uint16_t address, uint8_t value) {
    if (address < 0x6000) return false;
    if (address < 0x8000) {
        if (!_prgRam.empty()) _prgRam[(address - 0x6000u) % _prgRam.size()] = value;
        return true;
    }
    const bool odd = (address & 1u) != 0;
    switch (address & 0xe000u) {
    case 0x8000:
        if (odd) _registers[_bankSelect & 7u] = value;
        else _bankSelect = value;
        updateBanks();
        break;
    case 0xa000:
        if (odd) _ramProtect = value;
        else _horizontal = (value & 1u) != 0;
        break;
    case 0xc000:
        if (odd) {
            _counter = 0;
            _reload = true;
        } else {
            _latch = value;
        }
        break;
    default:
        if (odd) {
            _irqEnabled = true;
        } else {
            _irqEnabled = false;
            _irqPending = false;
        }
        break;
    }
    return true;
}

void Mmc3Mapper::clockCounter() {
    if (_counter == 0 || _reload) {
        _counter = _latch;
        _reload = false;
    } else {
        --_counter;
    }
    if (_counter == 0 && _irqEnabled) _irqPending = true;
}

void Mmc3Mapper::ppuAddress(uint16_t address) {
    const bool high = (address & 0x1000u) != 0;
    if (high && !_a12High) {
        if (_a12LowCycles >= a12FilterCycles) clockCounter();
    } else if (!high && _a12High) {
        _a12LowCycles = 0;
    }
    _a12High = high;
}

std::optional<uint8_t> Mmc3Mapper::peek(uint16_t address) const {
    if (address < 0x6000) return std::nullopt;
    if (address < 0x8000) {
        if (_prgRam.empty()) return std::nullopt;
        return _prgRam[(address - 0x6000u) % _prgRam.size()];
    }
    return static_cast<uint8_t>(_rom.progRomData[_prgOffset[(address >> 13) & 3u] + (address & 0x1fffu)]);
}

std::optional<uint8_t> Mmc3Mapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    return chrData()[_chrOffset[address >> 10] + (address & 0x3ffu)];
}

bool Mmc3Mapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (!_chrRam.empty()) _chrRam[_chrOffset[address >> 10] + (address & 0x3ffu)] = value;
    return true;
}

uint8_t Mmc3Mapper::ciramPage(uint16_t nametableAddress) const {
    return nromCiramPage(nametableAddress, !_horizontal);
}

std::string Mmc3Mapper::describeState() const {
    std::ostringstream out;
    out << "MMC3 select=$" << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
        << static_cast<unsigned>(_bankSelect) << std::dec << " R";
    for (const auto r : _registers) out << ' ' << static_cast<unsigned>(r);
    out << " PRG";
    for (const auto offset : _prgOffset) out << ' ' << offset / prgBankSize;
    out << " CHR";
    for (const auto offset : _chrOffset) out << ' ' << offset / chrBankSize;
    out << " CIRAM " << (_horizontal ? "horizontal [0,0,1,1]" : "vertical [0,1,0,1]") << " IRQ latch "
        << static_cast<unsigned>(_latch) << " counter " << static_cast<unsigned>(_counter)
        << (_reload ? " reload" : "") << (_irqEnabled ? " irq-on" : " irq-off") << (_irqPending ? " PENDING" : "");
    return out.str();
}

void Mmc3Mapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_prgRam.size()));
    out.bytes(_prgRam.data(), _prgRam.size());
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    out.u8(_bankSelect);
    out.bytes(_registers);
    out.boolean(_horizontal);
    out.u8(_ramProtect);
    out.u8(_latch);
    out.u8(_counter);
    out.boolean(_reload);
    out.boolean(_irqEnabled);
    out.boolean(_irqPending);
    out.boolean(_a12High);
    out.u8(_a12LowCycles);
}

void Mmc3Mapper::loadState(StateReader &in) {
    if (in.u32() != _prgRam.size()) throw StateError("savestate PRG-RAM size differs from this board");
    std::vector<uint8_t> prgRam(_prgRam.size());
    in.bytes(prgRam.data(), prgRam.size());
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    std::vector<uint8_t> chrRam(_chrRam.size());
    in.bytes(chrRam.data(), chrRam.size());
    const uint8_t bankSelect = in.u8();
    std::array<uint8_t, 8> registers{};
    in.bytes(registers);
    const bool horizontal = in.boolean();
    const uint8_t ramProtect = in.u8();
    const uint8_t latch = in.u8();
    const uint8_t counter = in.u8();
    const bool reload = in.boolean();
    const bool irqEnabled = in.boolean();
    const bool irqPending = in.boolean();
    const bool a12High = in.boolean();
    const uint8_t lowCycles = StateReader::bounded<uint8_t>(in.u8(), a12FilterCycles, "MMC3 A12 filter");
    _prgRam = std::move(prgRam);
    _chrRam = std::move(chrRam);
    _bankSelect = bankSelect;
    _registers = registers;
    _horizontal = horizontal;
    _ramProtect = ramProtect;
    _latch = latch;
    _counter = counter;
    _reload = reload;
    _irqEnabled = irqEnabled;
    _irqPending = irqPending;
    _a12High = a12High;
    _a12LowCycles = lowCycles;
    updateBanks();
}
} // namespace matnes
