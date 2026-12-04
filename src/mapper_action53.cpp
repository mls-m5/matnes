#include "mapper_action53.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
constexpr std::size_t bank8 = 8 * 1024;
constexpr std::size_t bank16 = 16 * 1024;
constexpr std::size_t chrRam32 = 32 * 1024;
enum Reg { Chr = 0, Inner = 1, Mode = 2, Outer = 3 };

// $5000-$5FFF value & $81 -> register index: $00, $01, $80, $81.
constexpr uint8_t selectIndex(uint8_t value) { return static_cast<uint8_t>((value & 1u) | ((value >> 6) & 2u)); }
} // namespace

Action53Mapper::Action53Mapper(const cartrige::RomData &rom) : _rom(rom) {
    const auto prgSize = _rom.progRomData.size();
    if (prgSize == 0 || prgSize % bank16 != 0) throw std::runtime_error("Action 53 requires PRG data in whole 16 KiB banks");
    if (_rom.charRomData.size() % bank8 != 0) throw std::runtime_error("Action 53 requires CHR data in whole 8 KiB banks");
    if (!_rom.trainerData.empty()) throw std::runtime_error("Action 53 trainers are not supported");
    // The board has 32 KiB of CHR-RAM; a larger NES 2.0 size is honoured.
    if (_rom.charRomData.empty()) _chrRam.assign(std::max(chrRam32, chrRamBytes(_rom)), 0);
    apply();
}

void Action53Mapper::apply() {
    const auto prgBanks = _rom.progRomData.size() / bank16;
    const unsigned mode = _regs[Mode];
    const unsigned outer = static_cast<unsigned>(_regs[Outer]) << 1;
    const unsigned mask = (2u << ((mode >> 4) & 3u)) - 1u;
    for (unsigned a14 = 0; a14 < 2; ++a14) {
        unsigned inner;
        if ((mode & 0x08u) == 0) {
            inner = (static_cast<unsigned>(_regs[Inner] & 0x0fu) << 1) | a14; // 32 KiB.
        } else if (a14 == ((mode >> 2) & 1u)) {
            inner = outer | a14; // The fixed half: the game's first or last bank.
        } else {
            inner = _regs[Inner] & 0x0fu;
        }
        const unsigned bank = (outer & ~mask) | (inner & mask);
        _prgOffset[a14] = (bank % prgBanks) * bank16;
    }
    const std::size_t chrSize = _chrRam.empty() ? _rom.charRomData.size() : _chrRam.size();
    _chrOffset = ((_regs[Chr] & 3u) * bank8) % chrSize;
}

bool Action53Mapper::write(uint16_t address, uint8_t value) {
    if (address >= 0x5000 && address < 0x6000) {
        _select = selectIndex(value);
        return true;
    }
    if (address < 0x8000) return false; // No work RAM.
    _regs[_select] = value;
    // Writes to $00/$01 in a one-screen mode also pick the page (AOROM games
    // whose bank writes carry it in bit 4).
    if ((_select == Chr || _select == Inner) && (_regs[Mode] & 0x02u) == 0) {
        _regs[Mode] = static_cast<uint8_t>((_regs[Mode] & ~1u) | ((value >> 4) & 1u));
    }
    apply();
    return true;
}

std::optional<uint8_t> Action53Mapper::peek(uint16_t address) const {
    if (address < 0x8000) return std::nullopt;
    return static_cast<uint8_t>(_rom.progRomData[_prgOffset[(address >> 14) & 1u] + (address & 0x3fffu)]);
}

std::optional<uint8_t> Action53Mapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    return chrData()[_chrOffset + address];
}

bool Action53Mapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (!_chrRam.empty()) _chrRam[_chrOffset + address] = value;
    return true;
}

uint8_t Action53Mapper::ciramPage(uint16_t nametableAddress) const {
    switch (_regs[Mode] & 3u) {
    case 0: return 0;
    case 1: return 1;
    case 2: return nromCiramPage(nametableAddress, true);
    default: return nromCiramPage(nametableAddress, false);
    }
}

std::string Action53Mapper::describeState() const {
    static constexpr const char *mirroring[] = {"one-screen [0]", "one-screen [1]", "vertical [0,1,0,1]",
                                                "horizontal [0,0,1,1]"};
    std::ostringstream out;
    out << std::hex << std::uppercase << "Action 53 sel=" << unsigned{_select} << " chr=$" << unsigned{_regs[Chr]}
        << " inner=$" << unsigned{_regs[Inner]} << " mode=$" << unsigned{_regs[Mode]} << " outer=$" << unsigned{_regs[Outer]}
        << std::dec << " PRG " << _prgOffset[0] / bank16 << ' ' << _prgOffset[1] / bank16 << " CHR " << _chrOffset / bank8
        << " CIRAM " << mirroring[_regs[Mode] & 3u];
    return out.str();
}

void Action53Mapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    for (const uint8_t reg : _regs) out.u8(reg);
    out.u8(_select);
}

void Action53Mapper::loadState(StateReader &in) {
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    std::vector<uint8_t> chrRam(_chrRam.size());
    in.bytes(chrRam.data(), chrRam.size());
    std::array<uint8_t, 4> regs{};
    for (auto &reg : regs) reg = in.u8();
    const auto select = StateReader::bounded<uint8_t>(in.u8(), 3, "Action 53 register select");
    _chrRam = std::move(chrRam);
    _regs = regs;
    _select = select;
    apply();
}
} // namespace matnes
