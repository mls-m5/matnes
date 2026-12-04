#include "mapper69.h"

#include <iomanip>
#include <sstream>

#include <stdexcept>

namespace matnes {
namespace {
constexpr std::size_t chrRamSize = 8 * 1024;
// Physical CIRAM page for each logical nametable 0..3, per command C mode.
constexpr std::array<std::array<uint8_t, 4>, 4> ciramPages = {{
    {0, 1, 0, 1}, // 0: vertical
    {0, 0, 1, 1}, // 1: horizontal
    {0, 0, 0, 0}, // 2: one-screen page 0
    {1, 1, 1, 1}, // 3: one-screen page 1
}};
}

Fme7Mapper::Fme7Mapper(const cartrige::RomData &rom, std::size_t prgRamSize, bool sunsoft5b) : _rom(rom) {
    if (sunsoft5b) _audio = std::make_unique<Sunsoft5bAudio>();
    if (prgRamSize % prgRamBankSize != 0 || prgRamSize > 64 * prgRamBankSize) {
        throw std::runtime_error("FME-7 work RAM must be whole 8 KiB banks, at most 512 KiB");
    }
    _prgRam.assign(prgRamSize, 0);
    const auto prgSize = _rom.progRomData.size();
    if (prgSize == 0 || prgSize % prgBankSize != 0) {
        throw std::runtime_error("FME-7 requires PRG data in whole 8 KiB banks");
    }
    if (prgSize > 64 * prgBankSize) throw std::runtime_error("FME-7 addresses at most 512 KiB PRG");
    if (_rom.charRomData.size() % chrBankSize != 0) {
        throw std::runtime_error("FME-7 requires CHR data in whole 1 KiB banks");
    }
    if (_rom.charRomData.size() > 256 * chrBankSize) throw std::runtime_error("FME-7 addresses at most 256 KiB CHR");
    if (!_rom.trainerData.empty()) throw std::runtime_error("FME-7 trainers are not supported");
    if ((_rom.header.flags6 & 0x08u) != 0) throw std::runtime_error("FME-7 boards have no four-screen mode");

    _prgBanks = prgSize / prgBankSize;
    _chrIsRam = _rom.charRomData.empty();
    if (_chrIsRam) _chrRam.assign(chrRamSize, 0);
    _chrBanks = (_chrIsRam ? chrRamSize : _rom.charRomData.size()) / chrBankSize;

    // Power-on registers are undefined; choose bank 0 everywhere. $E000 is
    // hard-wired to the last bank, so the reset vector is valid before any write.
    _prgOffset[3] = (_prgBanks - 1) * prgBankSize;
}

bool Fme7Mapper::write(uint16_t address, uint8_t value) {
    if (address < 0x6000) return false;
    if (address < 0x8000) {
        if (_lowIsRam && _ramEnabled && !_prgRam.empty()) _prgRam[_lowRamOffset + (address - 0x6000)] = value;
        return true; // ROM or disabled RAM: write-protected, still the cartridge's.
    }
    if (address < 0xa000) {
        _command = static_cast<uint8_t>(value & 0x0fu);
    } else if (address < 0xc000) {
        writeParameter(value);
    } else if (_audio) {
        if (address < 0xe000) _audio->writeSelect(value);
        else _audio->writeData(value);
    }
    return true; // On a plain FME-7 the 5B audio ports $C000..FFFF are not decoded.
}

void Fme7Mapper::writeParameter(uint8_t value) {
    switch (_command) {
    case 0x0: case 0x1: case 0x2: case 0x3: case 0x4: case 0x5: case 0x6: case 0x7:
        _chrOffset[_command] = (value % _chrBanks) * chrBankSize;
        break;
    case 0x8:
        _lowIsRam = (value & 0x40u) != 0;
        _ramEnabled = (value & 0x80u) != 0;
        _lowPrgOffset = ((value & 0x3fu) % _prgBanks) * prgBankSize;
        if (!_prgRam.empty()) _lowRamOffset = ((value & 0x3fu) % (_prgRam.size() / prgRamBankSize)) * prgRamBankSize;
        break;
    case 0x9: case 0xa: case 0xb:
        _prgOffset[_command - 0x9] = ((value & 0x3fu) % _prgBanks) * prgBankSize;
        break;
    case 0xc:
        _mirroring = static_cast<uint8_t>(value & 3u);
        break;
    case 0xd:
        _irqEnabled = (value & 0x01u) != 0;
        _counterEnabled = (value & 0x80u) != 0;
        _irqPending = false; // Every write acknowledges.
        break;
    case 0xe:
        _counter = static_cast<uint16_t>((_counter & 0xff00u) | value);
        break;
    case 0xf:
        _counter = static_cast<uint16_t>((_counter & 0x00ffu) | (value << 8));
        break;
    default:
        break;
    }
}

std::optional<uint8_t> Fme7Mapper::peek(uint16_t address) const {
    if (address < 0x6000) return std::nullopt;
    if (address < 0x8000) {
        const auto offset = static_cast<std::size_t>(address - 0x6000);
        if (_lowIsRam) {
            // Disabled, or no RAM on this board: open bus (decoded by the CPU map).
            if (!_ramEnabled || _prgRam.empty()) return std::nullopt;
            return _prgRam[_lowRamOffset + offset];
        }
        return static_cast<uint8_t>(_rom.progRomData[_lowPrgOffset + offset]);
    }
    const auto window = static_cast<std::size_t>((address - 0x8000) >> 13);
    const auto offset = static_cast<std::size_t>(address & 0x1fffu);
    return static_cast<uint8_t>(_rom.progRomData[_prgOffset[window] + offset]);
}

std::optional<uint8_t> Fme7Mapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    const auto offset = _chrOffset[address >> 10] + (address & 0x3ffu);
    if (_chrIsRam) return _chrRam[offset];
    return static_cast<uint8_t>(_rom.charRomData[offset]);
}

bool Fme7Mapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (_chrIsRam) _chrRam[_chrOffset[address >> 10] + (address & 0x3ffu)] = value;
    return true; // CHR-ROM writes are acknowledged but ignored.
}

uint8_t Fme7Mapper::ciramPage(uint16_t nametableAddress) const {
    return ciramPages[_mirroring][(nametableAddress >> 10) & 3u];
}

std::string Fme7Mapper::describeState() const {
    static constexpr const char *mirroring[] = {"vertical [0,1,0,1]", "horizontal [0,0,1,1]", "one-screen [0,0,0,0]",
                                                "one-screen [1,1,1,1]"};
    std::ostringstream out;
    out << "FME-7 cmd=" << static_cast<unsigned>(_command) << " $6000=";
    if (_lowIsRam) {
        out << (_ramEnabled ? "RAM" : "RAM(off)");
    } else {
        out << "PRG" << _lowPrgOffset / prgBankSize;
    }
    out << " PRG";
    for (std::size_t offset : _prgOffset) out << ' ' << offset / prgBankSize;
    out << " CHR";
    for (std::size_t offset : _chrOffset) out << ' ' << offset / chrBankSize;
    out << " CIRAM " << mirroring[_mirroring & 3u] << " IRQ $" << std::hex << std::uppercase << std::setw(4)
        << std::setfill('0') << _counter << std::dec << (_counterEnabled ? " count" : " stop")
        << (_irqEnabled ? " irq-on" : " irq-off") << (_irqPending ? " PENDING" : "");
    if (_audio) out << ' ' << _audio->describe();
    return out.str();
}

void Fme7Mapper::clockCpu() {
    if (_audio) _audio->clockCpu();
    if (!_counterEnabled) return;
    if (_counter == 0 && _irqEnabled) _irqPending = true;
    --_counter; // uint16_t wraps 0000 -> FFFF.
}
void Fme7Mapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_prgRam.size()));
    out.bytes(_prgRam.data(), _prgRam.size());
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    out.u8(_command);
    for (const auto offset : _prgOffset) out.u32(static_cast<uint32_t>(offset));
    for (const auto offset : _chrOffset) out.u32(static_cast<uint32_t>(offset));
    out.u32(static_cast<uint32_t>(_lowPrgOffset));
    out.u32(static_cast<uint32_t>(_lowRamOffset));
    out.boolean(_lowIsRam);
    out.boolean(_ramEnabled);
    out.u8(_mirroring);
    out.u16(_counter);
    out.boolean(_counterEnabled);
    out.boolean(_irqEnabled);
    out.boolean(_irqPending);
    if (_audio) _audio->saveState(out); // 5B boards only: FME-7 states keep their format.
}

void Fme7Mapper::loadState(StateReader &in) {
    // Read into locals and validate every offset before touching the mapper.
    if (in.u32() != _prgRam.size()) throw StateError("savestate PRG-RAM size differs from this board");
    std::vector<uint8_t> prgRam(_prgRam.size());
    in.bytes(prgRam.data(), prgRam.size());
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    std::vector<uint8_t> chrRam(_chrRam.size());
    in.bytes(chrRam.data(), chrRam.size());
    const uint8_t command = StateReader::bounded<uint8_t>(in.u8(), 15, "FME-7 command");
    const std::size_t prgSize = _rom.progRomData.size();
    const std::size_t chrSize = _chrIsRam ? _chrRam.size() : _rom.charRomData.size();
    std::array<std::size_t, 4> prgOffset{};
    for (auto &offset : prgOffset) offset = StateReader::bounded<std::size_t>(in.u32(), prgSize - prgBankSize, "FME-7 PRG bank");
    std::array<std::size_t, 8> chrOffset{};
    for (auto &offset : chrOffset) offset = StateReader::bounded<std::size_t>(in.u32(), chrSize - chrBankSize, "FME-7 CHR bank");
    const std::size_t lowPrg = StateReader::bounded<std::size_t>(in.u32(), prgSize - prgBankSize, "FME-7 $6000 bank");
    const std::size_t lowRam = in.u32();
    if (!_prgRam.empty() ? lowRam > _prgRam.size() - prgRamBankSize : lowRam != 0) throw StateError("savestate value out of range: FME-7 RAM bank");
    const bool lowIsRam = in.boolean();
    const bool ramEnabled = in.boolean();
    const uint8_t mirroring = StateReader::bounded<uint8_t>(in.u8(), 3, "FME-7 mirroring");
    const uint16_t counter = in.u16();
    const bool counterEnabled = in.boolean();
    const bool irqEnabled = in.boolean();
    const bool irqPending = in.boolean();
    std::unique_ptr<Sunsoft5bAudio> audio;
    if (_audio) {
        audio = std::make_unique<Sunsoft5bAudio>(*_audio);
        audio->loadState(in);
    }
    _prgRam = std::move(prgRam);
    _chrRam = std::move(chrRam);
    _command = command;
    _prgOffset = prgOffset;
    _chrOffset = chrOffset;
    _lowPrgOffset = lowPrg;
    _lowRamOffset = lowRam;
    _lowIsRam = lowIsRam;
    _ramEnabled = ramEnabled;
    _mirroring = mirroring;
    _counter = counter;
    _counterEnabled = counterEnabled;
    _irqEnabled = irqEnabled;
    _irqPending = irqPending;
    if (audio) _audio = std::move(audio);
}
} // namespace matnes
