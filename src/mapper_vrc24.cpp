#include "mapper_vrc24.h"

#include <sstream>
#include <stdexcept>

namespace matnes {
Vrc24Mapper::Vrc24Mapper(const cartrige::RomData &rom, std::size_t prgRamSize) : _rom(rom), _mapper(rom.header.mapper()) {
    const auto prgSize = _rom.progRomData.size();
    if (prgSize < 2 * prgBankSize || prgSize % prgBankSize != 0) throw std::runtime_error("VRC2/4 requires PRG data in 8 KiB banks");
    if (_rom.charRomData.size() % chrBankSize != 0) throw std::runtime_error("VRC2/4 requires CHR data in whole 1 KiB banks");
    if (!_rom.trainerData.empty()) throw std::runtime_error("VRC2/4 trainers are not supported");
    if ((_rom.header.flags6 & 0x08u) != 0) throw std::runtime_error("VRC2/4 has no four-screen mode");
    if (_mapper != 21 && _mapper != 22 && _mapper != 23 && _mapper != 25) _mapper = 21;
    if (_rom.charRomData.empty()) _chrRam.assign(chrRamBytes(_rom), 0);
    _prgRam.assign(prgRamSize < 8 * 1024 ? prgRamSize : 8 * 1024, 0);
}

unsigned Vrc24Mapper::registerSelect(uint16_t address) const {
    const auto line = [address](unsigned n) { return (address >> n) & 1u; };
    unsigned low = 0, high = 0;
    switch (_mapper) {
    case 21: low = line(1) | line(6); high = line(2) | line(7); break;
    case 22: low = line(1); high = line(0); break;
    case 23: low = line(0) | line(2); high = line(1) | line(3); break;
    default: low = line(1) | line(3); high = line(0) | line(2); break; // 25
    }
    return low | (high << 1);
}

std::size_t Vrc24Mapper::prgOffset(unsigned window) const {
    const std::size_t banks = _rom.progRomData.size() / prgBankSize;
    std::size_t bank = 0;
    switch (window) {
    case 0: bank = _swap ? banks - 2 : _prg[0]; break;
    case 1: bank = _prg[1]; break;
    case 2: bank = _swap ? _prg[0] : banks - 2; break;
    default: bank = banks - 1; break;
    }
    return (bank % banks) * prgBankSize;
}

std::size_t Vrc24Mapper::chrOffset(unsigned slot) const {
    const std::size_t banks = (_chrRam.empty() ? _rom.charRomData.size() : _chrRam.size()) / chrBankSize;
    const std::size_t bank = _mapper == 22 ? (_chr[slot] >> 1) : _chr[slot];
    return (bank % banks) * chrBankSize;
}

bool Vrc24Mapper::write(uint16_t address, uint8_t value) {
    if (address < 0x6000) return false;
    if (address < 0x8000) {
        if (!_prgRam.empty()) _prgRam[(address - 0x6000u) % _prgRam.size()] = value;
        return true;
    }
    const unsigned reg = registerSelect(address);
    switch (address & 0xf000u) {
    case 0x8000: _prg[0] = static_cast<uint8_t>(value & 0x1fu); break;
    case 0x9000:
        if (reg == 0) _mirroring = static_cast<uint8_t>(value & 3u);
        else if (reg == 2) _swap = (value & 2u) != 0;
        break;
    case 0xa000: _prg[1] = static_cast<uint8_t>(value & 0x1fu); break;
    case 0xf000:
        switch (reg) {
        case 0: _latch = static_cast<uint8_t>((_latch & 0xf0u) | (value & 0x0fu)); break;
        case 1: _latch = static_cast<uint8_t>((_latch & 0x0fu) | ((value & 0x0fu) << 4)); break;
        case 2:
            _irqEnableAfterAck = (value & 1u) != 0;
            _irqEnabled = (value & 2u) != 0;
            _cycleMode = (value & 4u) != 0;
            if (_irqEnabled) {
                _counter = _latch;
                _prescaler = 341;
            }
            _irqPending = false;
            break;
        default:
            _irqPending = false;
            _irqEnabled = _irqEnableAfterAck;
            break;
        }
        break;
    default: { // $B000-$E000: CHR nibbles, two banks per $1000 block.
        const unsigned slot = ((address - 0xb000u) >> 12) * 2 + (reg >> 1);
        uint16_t &bank = _chr[slot];
        if ((reg & 1u) == 0) bank = static_cast<uint16_t>((bank & 0x1f0u) | (value & 0x0fu));
        else bank = static_cast<uint16_t>((bank & 0x00fu) | ((value & 0x1fu) << 4));
        break;
    }
    }
    return true;
}

void Vrc24Mapper::clockCounter() {
    if (_counter == 0xff) {
        _counter = _latch;
        _irqPending = true;
    } else {
        ++_counter;
    }
}

void Vrc24Mapper::clockCpu() {
    if (!_irqEnabled) return;
    if (_cycleMode) {
        clockCounter();
        return;
    }
    _prescaler = static_cast<int16_t>(_prescaler - 3);
    if (_prescaler <= 0) {
        _prescaler = static_cast<int16_t>(_prescaler + 341);
        clockCounter();
    }
}

std::optional<uint8_t> Vrc24Mapper::peek(uint16_t address) const {
    if (address < 0x6000) return std::nullopt;
    if (address < 0x8000) {
        if (_prgRam.empty()) return std::nullopt;
        return _prgRam[(address - 0x6000u) % _prgRam.size()];
    }
    return static_cast<uint8_t>(_rom.progRomData[prgOffset((address >> 13) & 3u) + (address & 0x1fffu)]);
}

std::optional<uint8_t> Vrc24Mapper::ppuPeek(uint16_t address) const {
    if (address >= 0x2000) return std::nullopt;
    return chrData()[chrOffset(address >> 10) + (address & 0x3ffu)];
}

bool Vrc24Mapper::ppuWrite(uint16_t address, uint8_t value) {
    if (address >= 0x2000) return false;
    if (!_chrRam.empty()) _chrRam[chrOffset(address >> 10) + (address & 0x3ffu)] = value;
    return true;
}

uint8_t Vrc24Mapper::ciramPage(uint16_t nametableAddress) const {
    switch (_mirroring) {
    case 0: return nromCiramPage(nametableAddress, true);
    case 1: return nromCiramPage(nametableAddress, false);
    default: return static_cast<uint8_t>(_mirroring - 2);
    }
}

std::string Vrc24Mapper::describeState() const {
    std::ostringstream out;
    out << "VRC2/4 (mapper " << _mapper << ") PRG " << prgOffset(0) / prgBankSize << ' ' << prgOffset(1) / prgBankSize
        << ' ' << prgOffset(2) / prgBankSize << ' ' << prgOffset(3) / prgBankSize << " CHR";
    for (unsigned slot = 0; slot < 8; ++slot) out << ' ' << chrOffset(slot) / chrBankSize;
    static constexpr const char *mirroring[] = {"vertical", "horizontal", "one-screen [0]", "one-screen [1]"};
    out << " CIRAM " << mirroring[_mirroring & 3u] << " IRQ latch " << unsigned{_latch} << " counter " << unsigned{_counter}
        << (_cycleMode ? " cycle" : " scanline") << (_irqEnabled ? " irq-on" : " irq-off") << (_irqPending ? " PENDING" : "");
    return out.str();
}

void Vrc24Mapper::saveState(StateWriter &out) const {
    out.u32(static_cast<uint32_t>(_prgRam.size()));
    out.bytes(_prgRam.data(), _prgRam.size());
    out.u32(static_cast<uint32_t>(_chrRam.size()));
    out.bytes(_chrRam.data(), _chrRam.size());
    out.bytes(_prg);
    for (const auto bank : _chr) out.u16(bank);
    out.u8(_mirroring);
    out.boolean(_swap);
    out.u8(_latch);
    out.u8(_counter);
    out.u16(static_cast<uint16_t>(_prescaler));
    out.boolean(_irqEnabled);
    out.boolean(_irqEnableAfterAck);
    out.boolean(_cycleMode);
    out.boolean(_irqPending);
}

void Vrc24Mapper::loadState(StateReader &in) {
    if (in.u32() != _prgRam.size()) throw StateError("savestate PRG-RAM size differs from this board");
    std::vector<uint8_t> prgRam(_prgRam.size());
    in.bytes(prgRam.data(), prgRam.size());
    if (in.u32() != _chrRam.size()) throw StateError("savestate CHR-RAM size differs from this board");
    std::vector<uint8_t> chrRam(_chrRam.size());
    in.bytes(chrRam.data(), chrRam.size());
    std::array<uint8_t, 2> prg{};
    in.bytes(prg);
    std::array<uint16_t, 8> chr{};
    for (auto &bank : chr) bank = StateReader::bounded<uint16_t>(in.u16(), 0x1ff, "VRC CHR bank");
    const uint8_t mirroring = StateReader::bounded<uint8_t>(in.u8(), 3, "VRC mirroring");
    const bool swap = in.boolean();
    const uint8_t latch = in.u8();
    const uint8_t counter = in.u8();
    const auto prescaler = static_cast<int16_t>(StateReader::bounded<uint16_t>(in.u16(), 341, "VRC prescaler"));
    const bool enabled = in.boolean();
    const bool afterAck = in.boolean();
    const bool cycleMode = in.boolean();
    const bool pending = in.boolean();
    _prgRam = std::move(prgRam);
    _chrRam = std::move(chrRam);
    _prg = prg;
    _chr = chr;
    _mirroring = mirroring;
    _swap = swap;
    _latch = latch;
    _counter = counter;
    _prescaler = prescaler;
    _irqEnabled = enabled;
    _irqEnableAfterAck = afterAck;
    _cycleMode = cycleMode;
    _irqPending = pending;
}
} // namespace matnes
