#include "mapper_mmc2.h"

#include <sstream>
#include <stdexcept>

namespace matnes {
Mmc2Mapper::Mmc2Mapper(const cartrige::RomData &rom, bool mmc4, std::size_t prgRamSize) : _rom(rom), _mmc4(mmc4) {
    const std::string name = mmc4 ? "MMC4" : "MMC2";
    const auto prgSize = _rom.progRomData.size();
    if (prgSize < 32 * 1024 || prgSize % (16 * 1024) != 0) throw std::runtime_error(name + " requires PRG data in 16 KiB banks, at least 32 KiB");
    if (_rom.charRomData.size() % chrBankSize != 0) throw std::runtime_error(name + " requires CHR data in whole 4 KiB banks");
    if (!_rom.trainerData.empty()) throw std::runtime_error(name + " trainers are not supported");
    if ((_rom.header.flags6 & 0x08u) != 0) throw std::runtime_error(name + " has no four-screen mode");
    if (_rom.charRomData.empty()) _chrRam.assign(chrRamBytes(_rom), 0);
    if (mmc4) _prgRam.assign(prgRamSize < 8 * 1024 ? prgRamSize : 8 * 1024, 0);
    _horizontal = (_rom.header.flags6 & 0x01u) == 0;
}

std::size_t Mmc2Mapper::chrOffset(unsigned half) const {
    const std::size_t banks = (_chrRam.empty() ? _rom.charRomData.size() : _chrRam.size()) / chrBankSize;
    const uint8_t bank = _chr[2 * half + (_latchFe[half] ? 1u : 0u)];
    return (bank % banks) * chrBankSize;
}

bool Mmc2Mapper::write(uint16_t address, uint8_t value) {
    if (address < 0x6000) return false;
    if (address < 0x8000) {
        if (!_prgRam.empty()) _prgRam[(address - 0x6000u) % _prgRam.size()] = value;
        return true;
    }
    switch (address & 0xf000u) {
    case 0xa000: _prg = static_cast<uint8_t>(value & 0x0fu); break;
    case 0xb000: _chr[0] = static_cast<uint8_t>(value & 0x1fu); break;
    case 0xc000: _chr[1] = static_cast<uint8_t>(value & 0x1fu); break;
    case 0xd000: _chr[2] = static_cast<uint8_t>(value & 0x1fu); break;
    case 0xe000: _chr[3] = static_cast<uint8_t>(value & 0x1fu); break;
    case 0xf000: _horizontal = (value & 1u) != 0; break;
    default: break;
    }
    return true;
}

std::optional<uint8_t> Mmc2Mapper::peek(uint16_t address) const {
    if (address < 0x6000) return std::nullopt;
    if (address < 0x8000) {
        if (_prgRam.empty()) return std::nullopt;
        return _prgRam[(address - 0x6000u) % _prgRam.size()];
    }
    const auto prgSize = _rom.progRomData.size();
    std::size_t offset;
    if (_mmc4) {
        const std::size_t bank = address < 0xc000 ? (_prg % (prgSize / 0x4000)) * 0x4000 : prgSize - 0x4000;
        offset = bank + (address & 0x3fffu);
    } else {
        const std::size_t banks = prgSize / 0x2000;
        const std::size_t bank = address < 0xa000 ? _prg % banks : banks - 4 + ((address - 0x8000u) >> 13);
        offset = bank * 0x2000 + (address & 0x1fffu);
    }
    return static_cast<uint8_t>(_rom.progRomData[offset]);
}

std::optional<uint8_t> Mmc2Mapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    const unsigned half = (address >> 12) & 1u;
    return chrData()[chrOffset(half) + (address & 0x0fffu)];
}

std::optional<uint8_t> Mmc2Mapper::ppuRead(uint16_t address) {
    const auto value = ppuPeek(address);
    if (address < 0x2000) {
        const uint16_t low = address & 0x0fffu;
        const bool left = address < 0x1000;
        const bool exact = left && !_mmc4; // MMC2's left latch reacts to $0FD8 / $0FE8 only.
        if (exact ? low == 0x0fd8 : (low >= 0x0fd8 && low <= 0x0fdf)) _latchFe[left ? 0 : 1] = false;
        else if (exact ? low == 0x0fe8 : (low >= 0x0fe8 && low <= 0x0fef)) _latchFe[left ? 0 : 1] = true;
    }
    return value;
}

bool Mmc2Mapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (!_chrRam.empty()) _chrRam[chrOffset((address >> 12) & 1u) + (address & 0x0fffu)] = value;
    return true;
}

std::string Mmc2Mapper::describeState() const {
    std::ostringstream out;
    out << (_mmc4 ? "MMC4" : "MMC2") << " PRG " << unsigned{_prg} << " CHR " << unsigned{_chr[0]} << '/' << unsigned{_chr[1]}
        << (_latchFe[0] ? " [FE]" : " [FD]") << ' ' << unsigned{_chr[2]} << '/' << unsigned{_chr[3]}
        << (_latchFe[1] ? " [FE]" : " [FD]") << " CIRAM " << (_horizontal ? "horizontal [0,0,1,1]" : "vertical [0,1,0,1]");
    return out.str();
}

void Mmc2Mapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_prgRam.size()));
    out.bytes(_prgRam.data(), _prgRam.size());
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    out.u8(_prg);
    out.bytes(_chr);
    out.boolean(_latchFe[0]);
    out.boolean(_latchFe[1]);
    out.boolean(_horizontal);
}

void Mmc2Mapper::loadState(StateReader &in) {
    if (in.u32() != _prgRam.size()) throw StateError("savestate PRG-RAM size differs from this board");
    std::vector<uint8_t> prgRam(_prgRam.size());
    in.bytes(prgRam.data(), prgRam.size());
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    std::vector<uint8_t> chrRam(_chrRam.size());
    in.bytes(chrRam.data(), chrRam.size());
    const uint8_t prg = StateReader::bounded<uint8_t>(in.u8(), 0x0f, "MMC2 PRG bank");
    std::array<uint8_t, 4> chr{};
    in.bytes(chr);
    for (const auto bank : chr) StateReader::bounded<uint8_t>(bank, 0x1f, "MMC2 CHR bank");
    const bool latch0 = in.boolean();
    const bool latch1 = in.boolean();
    const bool horizontal = in.boolean();
    _prgRam = std::move(prgRam);
    _chrRam = std::move(chrRam);
    _prg = prg;
    _chr = chr;
    _latchFe = {latch0, latch1};
    _horizontal = horizontal;
}
} // namespace matnes
