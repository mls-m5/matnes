#include "mapper_mmc5.h"

#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
constexpr std::size_t bank8 = 8 * 1024;
}

Mmc5Mapper::Mmc5Mapper(const cartrige::RomData &rom, std::size_t prgRamSize) : _rom(rom) {
    const auto prgSize = _rom.progRomData.size();
    if (prgSize == 0 || prgSize % bank8 != 0) throw std::runtime_error("MMC5 requires PRG data in whole 8 KiB banks");
    if (prgSize > 128 * bank8) throw std::runtime_error("MMC5 addresses at most 1 MiB PRG");
    if (_rom.charRomData.size() % 1024 != 0) throw std::runtime_error("MMC5 requires CHR data in whole 1 KiB banks");
    if (!_rom.trainerData.empty()) throw std::runtime_error("MMC5 trainers are not supported");
    if (prgRamSize > 64 * 1024 || prgRamSize % bank8 != 0) throw std::runtime_error("MMC5 work RAM is 0-64 KiB in 8 KiB banks");
    _prgRam.assign(prgRamSize, 0);
    if (_rom.charRomData.empty()) _chrRam.assign(chrRamBytes(_rom), 0);
}

Mmc5Mapper::Window Mmc5Mapper::prgWindow(uint16_t address) const {
    constexpr std::size_t none = std::size_t(-1);
    // One 8 KiB slot from a register value plus `add` (the slot within a 16
    // or 32 KiB bank). Bit 7 selects ROM unless the slot is ROM-only.
    const auto slotFrom = [this](unsigned reg, unsigned add, bool romOnly) -> Window {
        if (romOnly || (reg & 0x80u) != 0) {
            return Window{false, (((reg & 0x7fu) + add) % (_rom.progRomData.size() / bank8)) * bank8};
        }
        if (_prgRam.empty()) return Window{true, none};
        return Window{true, (((reg & 0x07u) + add) % (_prgRam.size() / bank8)) * bank8};
    };
    if (address < 0x8000) return slotFrom(_prg[0] & 0x07u, 0, false); // $6000: always RAM.
    const unsigned slot = (address - 0x8000u) >> 13; // 0-3: $8000, $A000, $C000, $E000.
    switch (_prgMode & 3u) {
    case 0: return slotFrom(_prg[4] & 0x7cu, slot, true);
    case 1: return slot < 2 ? slotFrom(_prg[2] & ~1u, slot, false) : slotFrom(_prg[4] & 0x7eu, slot - 2, true);
    case 2:
        if (slot < 2) return slotFrom(_prg[2] & ~1u, slot, false);
        return slot == 2 ? slotFrom(_prg[3], 0, false) : slotFrom(_prg[4], 0, true);
    default: return slot == 3 ? slotFrom(_prg[4], 0, true) : slotFrom(_prg[1 + slot], 0, false);
    }
}

std::size_t Mmc5Mapper::chrOffset(uint16_t address) const {
    const bool large = (_ppuCtrl & 0x20u) != 0;
    const bool useB = large ? (renderingActive() ? !_spriteFetch : _lastSetB) : false;
    const unsigned slot = (address >> 10) & 7u; // 1 KiB slot.
    const std::size_t size = _chrRam.empty() ? _rom.charRomData.size() : _chrRam.size();
    std::size_t page = 0, unit = 1024;
    switch (_chrMode & 3u) {
    case 0: unit = 8192; page = useB ? _chr[11] : _chr[7]; break;
    case 1: unit = 4096; page = useB ? _chr[11] : _chr[slot < 4 ? 3 : 7]; break;
    case 2: unit = 2048; page = useB ? _chr[(slot & 2u) ? 11 : 9] : _chr[(slot / 2) * 2 + 1]; break;
    default: page = useB ? _chr[8 + (slot & 3u)] : _chr[slot]; break;
    }
    const std::size_t base = (page * unit) % size;
    return base + (address & (unit - 1));
}

void Mmc5Mapper::ppuRegisterWrite(uint8_t index, uint8_t value) {
    if (index == 0) {
        _ppuCtrl = value;
        if ((value & 0x20u) == 0) _lastSetB = false;
    } else if (index == 1) {
        _ppuMask = value;
    }
}

bool Mmc5Mapper::write(uint16_t address, uint8_t value) {
    if (address < 0x5000) return false;
    if (address < 0x6000) {
        if (address >= 0x5c00) {
            if (_exramMode == 3) return true;
            _exram[address - 0x5c00u] = (_exramMode <= 1 && !_inFrame) ? 0 : value;
            return true;
        }
        if (address >= 0x5113 && address <= 0x5117) {
            _prg[address - 0x5113u] = value;
            return true;
        }
        if (address >= 0x5120 && address <= 0x512b) {
            const unsigned index = address - 0x5120u;
            _chr[index] = static_cast<uint16_t>(value | (_chrUpper << 8));
            _lastSetB = index >= 8 && (_ppuCtrl & 0x20u) != 0;
            return true;
        }
        switch (address) {
        case 0x5100: _prgMode = static_cast<uint8_t>(value & 3u); break;
        case 0x5101: _chrMode = static_cast<uint8_t>(value & 3u); break;
        case 0x5102: _ramProtect[0] = static_cast<uint8_t>(value & 3u); break;
        case 0x5103: _ramProtect[1] = static_cast<uint8_t>(value & 3u); break;
        case 0x5104: _exramMode = static_cast<uint8_t>(value & 3u); break;
        case 0x5105: _ntMapping = value; break;
        case 0x5106: _fillTile = value; break;
        case 0x5107: _fillAttribute = static_cast<uint8_t>(value & 3u); break;
        case 0x5130: _chrUpper = static_cast<uint8_t>(value & 3u); break;
        case 0x5203: _irqCompare = value; break;
        case 0x5204: _irqEnabled = (value & 0x80u) != 0; break;
        case 0x5205: _multiplicand = value; break;
        case 0x5206: _multiplier = value; break;
        default: return false; // Audio and split registers: not decoded here.
        }
        return true;
    }
    const Window w = prgWindow(address);
    if (w.ram && w.offset != std::size_t(-1) && ramWritable()) _prgRam[w.offset + (address & 0x1fffu)] = value;
    return true;
}

std::optional<uint8_t> Mmc5Mapper::peek(uint16_t address) const {
    if (address < 0x5000) return std::nullopt;
    if (address < 0x6000) {
        if (address >= 0x5c00) {
            if (_exramMode < 2) return std::nullopt;
            return _exram[address - 0x5c00u];
        }
        switch (address) {
        case 0x5204:
            return static_cast<uint8_t>((_irqPending ? 0x80u : 0u) | (_inFrame ? 0x40u : 0u));
        case 0x5205: return static_cast<uint8_t>((_multiplicand * _multiplier) & 0xffu);
        case 0x5206: return static_cast<uint8_t>((_multiplicand * _multiplier) >> 8);
        default: return std::nullopt;
        }
    }
    const Window w = prgWindow(address);
    if (w.offset == std::size_t(-1)) return std::nullopt;
    if (w.ram) return _prgRam[w.offset + (address & 0x1fffu)];
    return static_cast<uint8_t>(_rom.progRomData[w.offset + (address & 0x1fffu)]);
}

std::optional<uint8_t> Mmc5Mapper::read(uint16_t address) {
    const auto value = peek(address);
    if (address == 0x5204) _irqPending = false;
    return value;
}

std::optional<uint8_t> Mmc5Mapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    return chrData()[chrOffset(address)];
}

bool Mmc5Mapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (!_chrRam.empty()) _chrRam[chrOffset(address)] = value;
    return true;
}

uint8_t Mmc5Mapper::ciramPage(uint16_t nametableAddress) const {
    return static_cast<uint8_t>((_ntMapping >> (2 * ((nametableAddress >> 10) & 3u))) & 1u);
}

std::optional<uint8_t> Mmc5Mapper::nametableRead(uint16_t address) const {
    const unsigned source = (_ntMapping >> (2 * ((address >> 10) & 3u))) & 3u;
    if (source == 2) return _exramMode <= 1 ? _exram[address & 0x3ffu] : uint8_t{0};
    if (source == 3) {
        if ((address & 0x3ffu) < 0x3c0) return _fillTile;
        return static_cast<uint8_t>(_fillAttribute * 0x55u);
    }
    return std::nullopt;
}

bool Mmc5Mapper::nametableWrite(uint16_t address, uint8_t value) {
    const unsigned source = (_ntMapping >> (2 * ((address >> 10) & 3u))) & 3u;
    if (source == 2) {
        if (_exramMode <= 1) _exram[address & 0x3ffu] = value;
        return true;
    }
    return source == 3; // Fill mode: writes go nowhere.
}

void Mmc5Mapper::ppuAddress(uint16_t address) {
    _idleCycles = 0;
    if (address >= 0x2000 && address < 0x3000) {
        if (address == _lastNametable) {
            if (++_nametableMatches == 2) {
                if (!_inFrame) {
                    _inFrame = true;
                    _scanline = 0;
                } else if (++_scanline == _irqCompare) {
                    _irqPending = true;
                }
            }
        } else {
            _lastNametable = address;
            _nametableMatches = 0;
        }
    } else {
        _nametableMatches = 0;
    }
}

void Mmc5Mapper::clockCpu() {
    if (_idleCycles < 3 && ++_idleCycles == 3) {
        _inFrame = false;
        _lastNametable = 0;
        _nametableMatches = 0;
    }
}

std::string Mmc5Mapper::describeState() const {
    std::ostringstream out;
    out << "MMC5 prg-mode " << unsigned{_prgMode} << " PRG";
    for (const auto r : _prg) out << ' ' << std::hex << unsigned{r} << std::dec;
    out << " chr-mode " << unsigned{_chrMode} << " CHR";
    for (const auto r : _chr) out << ' ' << r;
    out << " NT $" << std::hex << unsigned{_ntMapping} << " exram-mode " << unsigned{_exramMode} << std::dec
        << " IRQ line " << unsigned{_irqCompare} << " at " << unsigned{_scanline} << (_inFrame ? " in-frame" : "")
        << (_irqEnabled ? " irq-on" : " irq-off") << (_irqPending ? " PENDING" : "");
    return out.str();
}

void Mmc5Mapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_prgRam.size()));
    out.bytes(_prgRam.data(), _prgRam.size());
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    out.bytes(_exram);
    for (const uint8_t v : {_prgMode, _chrMode, _ramProtect[0], _ramProtect[1], _exramMode, _ntMapping, _fillTile,
                            _fillAttribute, _chrUpper, _ppuCtrl, _ppuMask, _irqCompare, _scanline, _nametableMatches,
                            _idleCycles, _multiplicand, _multiplier})
        out.u8(v);
    out.bytes(_prg);
    for (const auto r : _chr) out.u16(r);
    out.u16(_lastNametable);
    for (const bool b : {_lastSetB, _spriteFetch, _irqEnabled, _irqPending, _inFrame}) out.boolean(b);
}

void Mmc5Mapper::loadState(StateReader &in) {
    Mmc5Mapper next = *this;
    if (in.u32() != _prgRam.size()) throw StateError("savestate PRG-RAM size differs from this board");
    in.bytes(next._prgRam.data(), next._prgRam.size());
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    in.bytes(next._chrRam.data(), next._chrRam.size());
    in.bytes(next._exram);
    for (uint8_t *v : {&next._prgMode, &next._chrMode, &next._ramProtect[0], &next._ramProtect[1], &next._exramMode,
                       &next._ntMapping, &next._fillTile, &next._fillAttribute, &next._chrUpper, &next._ppuCtrl,
                       &next._ppuMask, &next._irqCompare, &next._scanline, &next._nametableMatches, &next._idleCycles,
                       &next._multiplicand, &next._multiplier})
        *v = in.u8();
    if (next._prgMode > 3 || next._chrMode > 3 || next._exramMode > 3 || next._fillAttribute > 3 || next._chrUpper > 3 ||
        next._nametableMatches > 2 || next._idleCycles > 3) {
        throw StateError("savestate value out of range: MMC5 register");
    }
    in.bytes(next._prg);
    for (auto &r : next._chr) r = StateReader::bounded<uint16_t>(in.u16(), 0x3ff, "MMC5 CHR bank");
    next._lastNametable = in.u16();
    for (bool *b : {&next._lastSetB, &next._spriteFetch, &next._irqEnabled, &next._irqPending, &next._inFrame}) *b = in.boolean();
    _prgRam = std::move(next._prgRam);
    _chrRam = std::move(next._chrRam);
    _exram = next._exram;
    _prgMode = next._prgMode;
    _chrMode = next._chrMode;
    _ramProtect = next._ramProtect;
    _exramMode = next._exramMode;
    _ntMapping = next._ntMapping;
    _fillTile = next._fillTile;
    _fillAttribute = next._fillAttribute;
    _prg = next._prg;
    _chr = next._chr;
    _chrUpper = next._chrUpper;
    _lastSetB = next._lastSetB;
    _ppuCtrl = next._ppuCtrl;
    _ppuMask = next._ppuMask;
    _spriteFetch = next._spriteFetch;
    _irqCompare = next._irqCompare;
    _irqEnabled = next._irqEnabled;
    _irqPending = next._irqPending;
    _inFrame = next._inFrame;
    _scanline = next._scanline;
    _lastNametable = next._lastNametable;
    _nametableMatches = next._nametableMatches;
    _idleCycles = next._idleCycles;
    _multiplicand = next._multiplicand;
    _multiplier = next._multiplier;
}
} // namespace matnes
