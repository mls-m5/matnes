#include "mapper_discrete.h"

#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
constexpr std::size_t bank16 = 16 * 1024;
constexpr std::size_t bank8 = 8 * 1024;

const char *kindName(DiscreteMapper::Kind kind) {
    switch (kind) {
    case DiscreteMapper::Kind::Uxrom: return "UxROM";
    case DiscreteMapper::Kind::Cnrom: return "CNROM";
    case DiscreteMapper::Kind::Axrom: return "AxROM";
    }
    return "?";
}
} // namespace

DiscreteMapper::DiscreteMapper(const cartrige::RomData &rom, Kind kind) : _rom(rom), _kind(kind) {
    const std::string name = kindName(kind);
    const auto prgSize = _rom.progRomData.size();
    if (prgSize == 0 || prgSize % bank16 != 0) throw std::runtime_error(name + " requires PRG data in whole 16 KiB banks");
    if (kind == Kind::Axrom && prgSize % (2 * bank16) != 0) throw std::runtime_error("AxROM requires PRG data in whole 32 KiB banks");
    if (kind == Kind::Cnrom && prgSize > 2 * bank16) throw std::runtime_error("CNROM has at most 32 KiB PRG");
    if (_rom.charRomData.size() % bank8 != 0) throw std::runtime_error(name + " requires CHR data in whole 8 KiB banks");
    if (kind != Kind::Cnrom && _rom.charRomData.size() > bank8) throw std::runtime_error(name + " has at most 8 KiB CHR");
    if (kind == Kind::Cnrom && _rom.charRomData.empty()) throw std::runtime_error("CNROM requires CHR-ROM");
    if (!_rom.trainerData.empty()) throw std::runtime_error(name + " trainers are not supported");
    if ((_rom.header.flags6 & 0x08u) != 0) throw std::runtime_error(name + " four-screen boards are not supported");
    _busConflicts = _rom.header.isNes2() && _rom.header.submapper() == 2;
    _vertical = (_rom.header.flags6 & 0x01u) != 0;
    if (_rom.charRomData.empty()) _chrRam.assign(bank8, 0);
    apply();
}

void DiscreteMapper::apply() {
    const auto prgSize = _rom.progRomData.size();
    switch (_kind) {
    case Kind::Uxrom:
        _prgOffset = {(_latch % (prgSize / bank16)) * bank16, prgSize - bank16};
        break;
    case Kind::Cnrom:
        _prgOffset = {0, prgSize - bank16}; // 16 KiB is mirrored, 32 KiB fills both.
        _chrOffset = (_latch % (_rom.charRomData.size() / bank8)) * bank8;
        break;
    case Kind::Axrom: {
        const std::size_t base = ((_latch & 0x0fu) % (prgSize / (2 * bank16))) * 2 * bank16;
        _prgOffset = {base, base + bank16};
        _page = static_cast<uint8_t>((_latch >> 4) & 1u);
        break;
    }
    }
}

bool DiscreteMapper::write(uint16_t address, uint8_t value) {
    if (address < 0x8000) return false; // No work RAM: $6000-$7FFF is open bus.
    _latch = _busConflicts ? static_cast<uint8_t>(value & *peek(address)) : value;
    apply();
    return true;
}

std::optional<uint8_t> DiscreteMapper::peek(uint16_t address) const {
    if (address < 0x8000) return std::nullopt;
    return static_cast<uint8_t>(_rom.progRomData[_prgOffset[(address >> 14) & 1u] + (address & 0x3fffu)]);
}

std::optional<uint8_t> DiscreteMapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    return chrData()[_chrOffset + address];
}

bool DiscreteMapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (!_chrRam.empty()) _chrRam[address] = value;
    return true;
}

uint8_t DiscreteMapper::ciramPage(uint16_t nametableAddress) const {
    if (_kind == Kind::Axrom) return _page;
    return nromCiramPage(nametableAddress, _vertical);
}

std::string DiscreteMapper::describeState() const {
    std::ostringstream out;
    out << kindName(_kind) << " latch=$" << std::hex << std::uppercase << static_cast<unsigned>(_latch) << std::dec
        << " PRG " << _prgOffset[0] / bank16 << ' ' << _prgOffset[1] / bank16 << " CHR " << _chrOffset / bank8
        << (_chrRam.empty() ? " ROM" : " RAM") << " CIRAM ";
    if (_kind == Kind::Axrom) out << "one-screen [" << unsigned{_page} << "]";
    else out << (_vertical ? "vertical [0,1,0,1]" : "horizontal [0,0,1,1]");
    out << (_busConflicts ? " bus-conflicts" : "");
    return out.str();
}

void DiscreteMapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    out.u8(_latch);
}

void DiscreteMapper::loadState(StateReader &in) {
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    std::vector<uint8_t> chrRam(_chrRam.size());
    in.bytes(chrRam.data(), chrRam.size());
    const uint8_t latch = in.u8();
    _chrRam = std::move(chrRam);
    _latch = latch;
    apply();
}
} // namespace matnes
