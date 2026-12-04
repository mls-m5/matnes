#include "mapper_discrete.h"

#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
constexpr std::size_t bank4 = 4 * 1024;
constexpr std::size_t bank8 = 8 * 1024;
constexpr std::size_t bank16 = 16 * 1024;
constexpr std::size_t bank32 = 32 * 1024;

const char *kindName(DiscreteMapper::Kind kind) {
    switch (kind) {
    case DiscreteMapper::Kind::Uxrom: return "UxROM";
    case DiscreteMapper::Kind::Cnrom: return "CNROM";
    case DiscreteMapper::Kind::Axrom: return "AxROM";
    case DiscreteMapper::Kind::ColorDreams: return "Color Dreams";
    case DiscreteMapper::Kind::Bnrom: return "BNROM";
    case DiscreteMapper::Kind::Nina001: return "NINA-001";
    case DiscreteMapper::Kind::Gxrom: return "GxROM";
    case DiscreteMapper::Kind::Camerica: return "Camerica BF909x";
    }
    return "?";
}

bool switchesChr(DiscreteMapper::Kind kind) {
    using K = DiscreteMapper::Kind;
    return kind == K::Cnrom || kind == K::ColorDreams || kind == K::Gxrom || kind == K::Nina001;
}
bool needs32k(DiscreteMapper::Kind kind) {
    using K = DiscreteMapper::Kind;
    return kind == K::Axrom || kind == K::ColorDreams || kind == K::Bnrom || kind == K::Nina001 || kind == K::Gxrom;
}
} // namespace

DiscreteMapper::Kind mapper34Kind(const cartrige::RomData &rom) {
    if (rom.header.isNes2() && rom.header.submapper() != 0) {
        return rom.header.submapper() == 1 ? DiscreteMapper::Kind::Nina001 : DiscreteMapper::Kind::Bnrom;
    }
    return rom.charRomData.size() > bank8 ? DiscreteMapper::Kind::Nina001 : DiscreteMapper::Kind::Bnrom;
}

DiscreteMapper::DiscreteMapper(const cartrige::RomData &rom, Kind kind) : _rom(rom), _kind(kind) {
    const std::string name = kindName(kind);
    const auto prgSize = _rom.progRomData.size();
    if (prgSize == 0 || prgSize % bank16 != 0) throw std::runtime_error(name + " requires PRG data in whole 16 KiB banks");
    // AxROM with one 16 KiB bank (e.g. blargg's oam3) mirrors it into both halves.
    const bool axrom16 = kind == Kind::Axrom && prgSize == bank16;
    if (needs32k(kind) && prgSize % bank32 != 0 && !axrom16) {
        throw std::runtime_error(name + " requires PRG data in whole 32 KiB banks (AxROM: or one 16 KiB bank)");
    }
    if (kind == Kind::Cnrom && prgSize > bank32) throw std::runtime_error("CNROM has at most 32 KiB PRG");
    if (_rom.charRomData.size() % bank8 != 0) throw std::runtime_error(name + " requires CHR data in whole 8 KiB banks");
    if (!switchesChr(kind) && _rom.charRomData.size() > bank8) throw std::runtime_error(name + " has at most 8 KiB CHR");
    if (kind == Kind::Cnrom && _rom.charRomData.empty()) throw std::runtime_error("CNROM requires CHR-ROM");
    if (!_rom.trainerData.empty()) throw std::runtime_error(name + " trainers are not supported");
    if ((_rom.header.flags6 & 0x08u) != 0) throw std::runtime_error(name + " four-screen boards are not supported");
    _busConflicts = _rom.header.isNes2() && _rom.header.submapper() == 2 && kind != Kind::Bnrom && kind != Kind::Nina001;
    _vertical = (_rom.header.flags6 & 0x01u) != 0;
    if (_rom.charRomData.empty()) _chrRam.assign(chrRamBytes(_rom), 0);
    if (kind == Kind::Nina001) _prgRam.assign(bank8, 0);
    apply();
}

void DiscreteMapper::apply() {
    const auto prgSize = _rom.progRomData.size();
    const std::size_t chrSize = _chrRam.empty() ? _rom.charRomData.size() : _chrRam.size();
    const auto prg32 = [&](unsigned bank) {
        if (prgSize < bank32) { // AxROM with 16 KiB: mirrored.
            _prgOffset = {0, 0};
            return;
        }
        const std::size_t base = (bank % (prgSize / bank32)) * bank32;
        _prgOffset = {base, base + bank16};
    };
    const auto chr8 = [&](unsigned bank) {
        const std::size_t base = (bank % (chrSize / bank8)) * bank8;
        _chrOffset = {base, base + bank4};
    };
    switch (_kind) {
    case Kind::Uxrom:
    case Kind::Camerica:
        _prgOffset = {(_latch % (prgSize / bank16)) * bank16, prgSize - bank16};
        chr8(0);
        break;
    case Kind::Cnrom:
        _prgOffset = {0, prgSize - bank16}; // 16 KiB is mirrored, 32 KiB fills both.
        chr8(_latch);
        break;
    case Kind::Axrom:
        prg32(_latch & 0x0fu);
        chr8(0);
        _page = static_cast<uint8_t>((_latch >> 4) & 1u);
        break;
    case Kind::ColorDreams:
        prg32(_latch & 0x03u);
        chr8(_latch >> 4);
        break;
    case Kind::Bnrom:
        prg32(_latch);
        chr8(0);
        break;
    case Kind::Nina001:
        prg32(_latch & 0x01u);
        _chrOffset = {(_chrLatch[0] % (chrSize / bank4)) * bank4, (_chrLatch[1] % (chrSize / bank4)) * bank4};
        break;
    case Kind::Gxrom:
        prg32((_latch >> 4) & 0x03u);
        chr8(_latch & 0x03u);
        break;
    }
}

bool DiscreteMapper::write(uint16_t address, uint8_t value) {
    if (_kind == Kind::Nina001 && address >= 0x6000 && address < 0x8000) {
        _prgRam[address - 0x6000u] = value;
        if (address == 0x7ffd) _latch = value;
        else if (address == 0x7ffe) _chrLatch[0] = value;
        else if (address == 0x7fff) _chrLatch[1] = value;
        apply();
        return true;
    }
    if (address < 0x8000) return false; // No work RAM: $6000-$7FFF is open bus.
    if (_kind == Kind::Nina001) return true; // Its registers live at $7FFD-$7FFF.
    const auto data = _busConflicts ? static_cast<uint8_t>(value & *peek(address)) : value;
    if (_kind == Kind::Camerica) {
        if (address >= 0x9000 && address < 0xa000) {
            _oneScreenControl = true;
            _page = static_cast<uint8_t>((data >> 4) & 1u);
        } else if (address >= 0xc000) {
            _latch = data;
        }
    } else {
        _latch = data;
    }
    apply();
    return true;
}

std::optional<uint8_t> DiscreteMapper::peek(uint16_t address) const {
    if (address < 0x8000) {
        if (_prgRam.empty() || address < 0x6000) return std::nullopt;
        return _prgRam[address - 0x6000u];
    }
    return static_cast<uint8_t>(_rom.progRomData[_prgOffset[(address >> 14) & 1u] + (address & 0x3fffu)]);
}

std::optional<uint8_t> DiscreteMapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    return chrData()[_chrOffset[(address >> 12) & 1u] + (address & 0x0fffu)];
}

bool DiscreteMapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (!_chrRam.empty()) _chrRam[_chrOffset[(address >> 12) & 1u] + (address & 0x0fffu)] = value;
    return true;
}

uint8_t DiscreteMapper::ciramPage(uint16_t nametableAddress) const {
    if (_kind == Kind::Axrom || _oneScreenControl) return _page;
    return nromCiramPage(nametableAddress, _vertical);
}

std::string DiscreteMapper::describeState() const {
    std::ostringstream out;
    out << kindName(_kind) << " latch=$" << std::hex << std::uppercase << static_cast<unsigned>(_latch) << std::dec
        << " PRG " << _prgOffset[0] / bank16 << ' ' << _prgOffset[1] / bank16 << " CHR " << _chrOffset[0] / bank4 << ' '
        << _chrOffset[1] / bank4 << (_chrRam.empty() ? " ROM" : " RAM") << " CIRAM ";
    if (_kind == Kind::Axrom || _oneScreenControl) out << "one-screen [" << unsigned{_page} << "]";
    else out << (_vertical ? "vertical [0,1,0,1]" : "horizontal [0,0,1,1]");
    out << (_busConflicts ? " bus-conflicts" : "");
    return out.str();
}

void DiscreteMapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    out.u8(_latch);
    // Later kinds append their extra state; the first three keep their format.
    if (_kind == Kind::Nina001) {
        out.bytes(_prgRam.data(), _prgRam.size());
        out.u8(_chrLatch[0]);
        out.u8(_chrLatch[1]);
    } else if (_kind == Kind::Camerica) {
        out.boolean(_oneScreenControl);
        out.u8(_page);
    }
}

void DiscreteMapper::loadState(StateReader &in) {
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    std::vector<uint8_t> chrRam(_chrRam.size());
    in.bytes(chrRam.data(), chrRam.size());
    const uint8_t latch = in.u8();
    std::vector<uint8_t> prgRam(_prgRam.size());
    std::array<uint8_t, 2> chrLatch = _chrLatch;
    bool oneScreen = _oneScreenControl;
    uint8_t page = _page;
    if (_kind == Kind::Nina001) {
        in.bytes(prgRam.data(), prgRam.size());
        chrLatch[0] = in.u8();
        chrLatch[1] = in.u8();
    } else if (_kind == Kind::Camerica) {
        oneScreen = in.boolean();
        page = StateReader::bounded<uint8_t>(in.u8(), 1, "Camerica CIRAM page");
    }
    _chrRam = std::move(chrRam);
    _prgRam = std::move(prgRam);
    _latch = latch;
    _chrLatch = chrLatch;
    _oneScreenControl = oneScreen;
    _page = page;
    apply();
}
} // namespace matnes
