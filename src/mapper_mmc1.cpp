#include "mapper_mmc1.h"

#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
// Physical CIRAM page for logical nametables 0..3, per control bits 0-1.
constexpr std::array<std::array<uint8_t, 4>, 4> ciramPages = {{
    {0, 0, 0, 0}, // 0: one-screen, lower page
    {1, 1, 1, 1}, // 1: one-screen, upper page
    {0, 1, 0, 1}, // 2: vertical
    {0, 0, 1, 1}, // 3: horizontal
}};
} // namespace

Mmc1Mapper::Mmc1Mapper(const cartrige::RomData &rom, std::size_t prgRamSize) : _rom(rom) {
    const auto prgSize = _rom.progRomData.size();
    if (prgSize == 0 || prgSize % prgBankSize != 0) throw std::runtime_error("MMC1 requires PRG data in whole 16 KiB banks");
    if (prgSize > 32 * prgBankSize) throw std::runtime_error("MMC1 addresses at most 512 KiB PRG");
    if (_rom.charRomData.size() % chrBankSize != 0) throw std::runtime_error("MMC1 requires CHR data in whole 4 KiB banks");
    if (_rom.charRomData.size() > 32 * chrBankSize) throw std::runtime_error("MMC1 addresses at most 128 KiB CHR");
    if (!_rom.trainerData.empty()) throw std::runtime_error("MMC1 trainers are not supported");
    if ((_rom.header.flags6 & 0x08u) != 0) throw std::runtime_error("MMC1 boards have no four-screen mode");
    if (prgRamSize > 32 * 1024 || prgRamSize % (8 * 1024) != 0) throw std::runtime_error("MMC1 work RAM is 0-32 KiB in 8 KiB banks");
    _prgRam.assign(prgRamSize, 0);
    _prgBanks = prgSize / prgBankSize;
    if (_rom.charRomData.empty()) _chrRam.assign(chrRamBytes(_rom), 0);
    _chrBanks = (_chrRam.empty() ? _rom.charRomData.size() : _chrRam.size()) / chrBankSize;
    updateBanks();
}

bool Mmc1Mapper::ramEnabled() const {
    if (_prgRam.empty() || (_prg & 0x10u) != 0) return false;
    // SNROM: CHR bank 0 bit 4 drives the (8 KiB) RAM's second chip enable.
    const bool snrom = !_chrRam.empty() && _prgBanks <= 16 && _prgRam.size() <= 8 * 1024;
    return !(snrom && (_chr0 & 0x10u) != 0);
}

std::size_t Mmc1Mapper::ramOffset(uint16_t address) const {
    // SXROM (32 KiB): CHR bank 0 bits 2-3 select the 8 KiB bank; SOROM
    // (16 KiB): bit 3.
    std::size_t bank = 0;
    if (_prgRam.size() >= 32 * 1024) bank = (_chr0 >> 2) & 3u;
    else if (_prgRam.size() >= 16 * 1024) bank = (_chr0 >> 3) & 1u;
    return (bank * 8 * 1024 + (address - 0x6000u)) % _prgRam.size();
}

void Mmc1Mapper::updateBanks() {
    // SUROM: CHR bank 0 bit 4 picks the 256 KiB half; otherwise there is one.
    const std::size_t outer = _prgBanks > 16 ? (_chr0 & 0x10u) : 0u;
    const std::size_t bank = _prg & 0x0fu;
    std::size_t low = 0, high = 0;
    switch ((_control >> 2) & 3u) {
    case 0: case 1: low = outer + (bank & ~std::size_t{1}); high = low + 1; break; // 32 KiB.
    case 2: low = outer; high = outer + bank; break;                              // First fixed.
    default: low = outer + bank; high = outer + 15; break;                       // Last fixed.
    }
    _prgOffset = {(low % _prgBanks) * prgBankSize, (high % _prgBanks) * prgBankSize};
    if ((_control & 0x10u) != 0) { // Two 4 KiB banks.
        _chrOffset = {(_chr0 % _chrBanks) * chrBankSize, (_chr1 % _chrBanks) * chrBankSize};
    } else { // One 8 KiB bank; the low bit of CHR bank 0 is ignored.
        const std::size_t base = _chr0 & ~1u;
        _chrOffset = {(base % _chrBanks) * chrBankSize, ((base + 1) % _chrBanks) * chrBankSize};
    }
}

void Mmc1Mapper::writeRegister(uint16_t address, uint8_t value) {
    switch ((address >> 13) & 3u) {
    case 0: _control = static_cast<uint8_t>(value & 0x1fu); break;
    case 1: _chr0 = static_cast<uint8_t>(value & 0x1fu); break;
    case 2: _chr1 = static_cast<uint8_t>(value & 0x1fu); break;
    default: _prg = static_cast<uint8_t>(value & 0x1fu); break;
    }
    updateBanks();
}

bool Mmc1Mapper::write(uint16_t address, uint8_t value) {
    if (address < 0x6000) return false;
    if (address < 0x8000) {
        if (ramEnabled()) _prgRam[ramOffset(address)] = value;
        return true;
    }
    const bool consecutive = _cycle == _lastWriteCycle + 1;
    _lastWriteCycle = _cycle;
    if (consecutive) return true; // The second write of a read-modify-write is ignored.
    if ((value & 0x80u) != 0) {
        _shift = 0;
        _shiftCount = 0;
        _control = static_cast<uint8_t>(_control | 0x0cu);
        updateBanks();
        return true;
    }
    _shift = static_cast<uint8_t>(_shift | ((value & 1u) << _shiftCount));
    if (++_shiftCount == 5) {
        writeRegister(address, _shift);
        _shift = 0;
        _shiftCount = 0;
    }
    return true;
}

std::optional<uint8_t> Mmc1Mapper::peek(uint16_t address) const {
    if (address < 0x6000) return std::nullopt;
    if (address < 0x8000) {
        if (!ramEnabled()) return std::nullopt; // Open bus.
        return _prgRam[ramOffset(address)];
    }
    return static_cast<uint8_t>(_rom.progRomData[_prgOffset[(address >> 14) & 1u] + (address & 0x3fffu)]);
}

std::optional<uint8_t> Mmc1Mapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    return chrData()[_chrOffset[(address >> 12) & 1u] + (address & 0x0fffu)];
}

bool Mmc1Mapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (!_chrRam.empty()) _chrRam[_chrOffset[(address >> 12) & 1u] + (address & 0x0fffu)] = value;
    return true; // CHR-ROM writes are acknowledged but ignored.
}

uint8_t Mmc1Mapper::ciramPage(uint16_t nametableAddress) const {
    return ciramPages[_control & 3u][(nametableAddress >> 10) & 3u];
}

std::string Mmc1Mapper::describeState() const {
    static constexpr const char *mirroring[] = {"one-screen [0,0,0,0]", "one-screen [1,1,1,1]", "vertical [0,1,0,1]",
                                                "horizontal [0,0,1,1]"};
    std::ostringstream out;
    out << "MMC1 control=$" << std::hex << std::uppercase << static_cast<unsigned>(_control) << " prg-mode "
        << std::dec << ((_control >> 2) & 3u) << " PRG " << _prgOffset[0] / prgBankSize << ' '
        << _prgOffset[1] / prgBankSize << " CHR " << ((_control & 0x10u) ? "4K " : "8K ") << _chrOffset[0] / chrBankSize
        << ' ' << _chrOffset[1] / chrBankSize << " CIRAM " << mirroring[_control & 3u] << " shift "
        << static_cast<unsigned>(_shiftCount) << "/5" << (ramEnabled() ? " ram-on" : " ram-off");
    return out.str();
}

void Mmc1Mapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_prgRam.size()));
    out.bytes(_prgRam.data(), _prgRam.size());
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    out.u8(_shift);
    out.u8(_shiftCount);
    out.u8(_control);
    out.u8(_chr0);
    out.u8(_chr1);
    out.u8(_prg);
    out.u64(_cycle);
    out.u64(_lastWriteCycle);
}

void Mmc1Mapper::loadState(StateReader &in) {
    // Read into locals and validate everything before touching the mapper.
    if (in.u32() != _prgRam.size()) throw StateError("savestate PRG-RAM size differs from this board");
    std::vector<uint8_t> prgRam(_prgRam.size());
    in.bytes(prgRam.data(), prgRam.size());
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    std::vector<uint8_t> chrRam(_chrRam.size());
    in.bytes(chrRam.data(), chrRam.size());
    const uint8_t shift = StateReader::bounded<uint8_t>(in.u8(), 0x1f, "MMC1 shift register");
    const uint8_t shiftCount = StateReader::bounded<uint8_t>(in.u8(), 4, "MMC1 shift count");
    const uint8_t control = StateReader::bounded<uint8_t>(in.u8(), 0x1f, "MMC1 control");
    const uint8_t chr0 = StateReader::bounded<uint8_t>(in.u8(), 0x1f, "MMC1 CHR bank 0");
    const uint8_t chr1 = StateReader::bounded<uint8_t>(in.u8(), 0x1f, "MMC1 CHR bank 1");
    const uint8_t prg = StateReader::bounded<uint8_t>(in.u8(), 0x1f, "MMC1 PRG bank");
    const uint64_t cycle = in.u64();
    const uint64_t lastWrite = in.u64();
    _prgRam = std::move(prgRam);
    _chrRam = std::move(chrRam);
    _shift = shift;
    _shiftCount = shiftCount;
    _control = control;
    _chr0 = chr0;
    _chr1 = chr1;
    _prg = prg;
    _cycle = cycle;
    _lastWriteCycle = lastWrite;
    updateBanks();
}
} // namespace matnes
