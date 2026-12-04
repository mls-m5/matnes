#include "nes_ppu.h"

#include <stdexcept>

namespace matnes {
namespace {
constexpr uint8_t statusVblank = 0x80;
constexpr uint8_t controlIncrement32 = 0x04;
constexpr uint8_t maskGrayscale = 0x01;
}

void NesPpu::clockDot(Cartridge &) {}

uint16_t NesPpu::ciramOffset(uint16_t address) const {
    const auto nametable = static_cast<uint16_t>(0x2000u + (address & 0x0fffu)); // $3000..3EFF mirrors.
    return static_cast<uint16_t>(_cartridge->ciramPage(nametable) * 0x400u + (nametable & 0x3ffu));
}

uint8_t NesPpu::readPalette(uint16_t address) const {
    const uint8_t value = static_cast<uint8_t>(_palette[paletteIndex(address)] & 0x3fu);
    return (_mask & maskGrayscale) ? static_cast<uint8_t>(value & 0x30u) : value;
}

uint8_t NesPpu::peekVram(uint16_t address) const {
    address &= 0x3fffu;
    if (!_cartridge) return 0;
    if (address < 0x2000) return _cartridge->ppuPeek(address).value_or(0);
    if (address < 0x3f00) return _ciram[ciramOffset(address)];
    return readPalette(address);
}

uint8_t NesPpu::readVram(uint16_t address) {
    address &= 0x3fffu;
    if (!_cartridge) throw std::logic_error("PPU has no cartridge attached");
    if (address < 0x2000) return _cartridge->ppuRead(address).value_or(0);
    if (address < 0x3f00) return _ciram[ciramOffset(address)];
    return readPalette(address);
}

void NesPpu::writeVram(uint16_t address, uint8_t value) {
    address &= 0x3fffu;
    if (!_cartridge) throw std::logic_error("PPU has no cartridge attached");
    if (address < 0x2000) {
        _cartridge->ppuWrite(address, value);
    } else if (address < 0x3f00) {
        _ciram[ciramOffset(address)] = value;
    } else {
        _palette[paletteIndex(address)] = static_cast<uint8_t>(value & 0x3fu);
    }
}

void NesPpu::incrementAddress() {
    // Outside rendering only; the rendering-time Y/X increment glitch is C2.
    const unsigned step = (_control & controlIncrement32) ? 32u : 1u;
    _scroll.v = static_cast<uint16_t>((_scroll.v + step) & 0x7fffu);
}

void NesPpu::writeRegister(uint8_t index, uint8_t value) {
    _ioLatch = value;
    switch (index & 7u) {
    case 0:
        _control = value;
        _scroll = writeControl(_scroll, value);
        break;
    case 1: _mask = value; break;
    case 2: break; // PPUSTATUS is read-only; only the latch is driven.
    case 3: _oamAddress = value; break;
    case 4: _oam[_oamAddress++] = value; break;
    case 5: _scroll = writeScroll(_scroll, value); break;
    case 6: _scroll = writeAddress(_scroll, value); break;
    default:
        writeVram(_scroll.v, value);
        incrementAddress();
        break;
    }
}

uint8_t NesPpu::dataRead() const {
    const auto address = static_cast<uint16_t>(_scroll.v & 0x3fffu);
    if (address < 0x3f00) return _readBuffer;
    // Palette reads are immediate; the top two bits come from the latch.
    return static_cast<uint8_t>(readPalette(address) | (_ioLatch & 0xc0u));
}

uint8_t NesPpu::readRegister(uint8_t index) {
    uint8_t value = _ioLatch;
    switch (index & 7u) {
    case 2:
        value = statusRead();
        _status = static_cast<uint8_t>(_status & ~statusVblank);
        _scroll.w = false;
        break;
    case 4:
        value = _oam[_oamAddress];
        if ((_oamAddress & 3u) == 2u) value = static_cast<uint8_t>(value & 0xe3u); // Unimplemented attribute bits.
        break;
    case 7: {
        value = dataRead();
        const auto address = static_cast<uint16_t>(_scroll.v & 0x3fffu);
        // A palette read refills the buffer from the nametable underneath.
        _readBuffer = readVram(address < 0x3f00 ? address : static_cast<uint16_t>(address - 0x1000u));
        incrementAddress();
        break;
    }
    default: break; // Write-only registers return the PPU latch.
    }
    _ioLatch = value;
    return value;
}

std::optional<uint8_t> NesPpu::peekRegister(uint8_t index) const {
    switch (index & 7u) {
    case 2: return statusRead();
    case 4:
        return (_oamAddress & 3u) == 2u ? static_cast<uint8_t>(_oam[_oamAddress] & 0xe3u) : _oam[_oamAddress];
    case 7: return dataRead();
    default: return _ioLatch;
    }
}
} // namespace matnes
