#include "nes_ppu.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace matnes {
namespace {
constexpr uint8_t statusVblank = 0x80;
constexpr uint8_t controlIncrement32 = 0x04;
constexpr uint8_t controlBackgroundTable = 0x10;
constexpr uint8_t maskGrayscale = 0x01;
constexpr uint8_t maskBackgroundLeft = 0x02;
constexpr uint8_t maskBackground = 0x08;

// Composite NTSC model (after Bisqwit's palette generator): each colour is a
// square wave between two voltage levels in 12 phases; decode as YIQ.
std::array<ScreenFrames::Pixel, 64> generatePalette() {
    constexpr double levels[8] = {0.350, 0.518, 0.962, 1.550, 1.094, 1.506, 1.962, 1.962};
    constexpr double black = 0.518, white = 1.962;
    std::array<ScreenFrames::Pixel, 64> rgb{};
    for (unsigned index = 0; index < 64; ++index) {
        const unsigned hue = index & 0x0fu, level = (index >> 4) & 3u;
        const double low = levels[level + (hue == 0 ? 4u : 0u)];
        const double high = levels[level + (hue < 0x0d ? 4u : 0u)];
        double y = 0, i = 0, q = 0;
        for (unsigned phase = 0; phase < 12; ++phase) {
            double signal = ((hue + phase) % 12u < 6u) ? high : low;
            if (hue >= 0x0e) signal = black;
            signal = (signal - black) / (white - black) / 12.0;
            const double angle = std::numbers::pi * phase / 6.0;
            y += signal;
            i += signal * std::cos(angle);
            q += signal * std::sin(angle);
        }
        const auto channel = [](double value) {
            return static_cast<uint8_t>(std::clamp(std::lround(255.0 * std::clamp(value, 0.0, 1.0)), 0L, 255L));
        };
        rgb[index] = {channel(y + 0.946882 * i + 0.623557 * q), channel(y - 0.274788 * i - 0.635691 * q),
                      channel(y - 1.108545 * i + 1.709007 * q), 255};
    }
    return rgb;
}
}

const std::array<ScreenFrames::Pixel, 64> &nesRgbPalette() {
    static const auto palette = generatePalette();
    return palette;
}

void NesPpu::setTiming(const TimingProfile &timing) {
    _lines = timing.scanlines;
    _oddFrameSkip = timing.oddFrameSkip;
    _scanline = _lines - 1;
    _dot = 0;
}

// ---- Memory -----------------------------------------------------------------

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
    // Every CHR fetch reaches the mapper: a bank switch mid-frame takes effect.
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

// ---- CPU registers ----------------------------------------------------------

void NesPpu::incrementAfterData() {
    if (renderingEnabled() && renderingLine()) {
        // During rendering $2007 access bumps coarse X and Y at once.
        _scroll.v = incrementFineY(incrementCoarseX(_scroll.v));
        return;
    }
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
        incrementAfterData();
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
        incrementAfterData();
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

// ---- Raster -----------------------------------------------------------------

void NesPpu::clockDot(Cartridge &cartridge) {
    if (!_cartridge) _cartridge = &cartridge;
    renderDot();
    advance();
}

void NesPpu::loadShifters() {
    _patternLow = static_cast<uint16_t>((_patternLow & 0xff00u) | _nextLow);
    _patternHigh = static_cast<uint16_t>((_patternHigh & 0xff00u) | _nextHigh);
    _attributeLow = static_cast<uint16_t>((_attributeLow & 0xff00u) | ((_nextAttribute & 1u) ? 0xffu : 0x00u));
    _attributeHigh = static_cast<uint16_t>((_attributeHigh & 0xff00u) | ((_nextAttribute & 2u) ? 0xffu : 0x00u));
}

void NesPpu::fetchBackground() {
    const auto patternBase = static_cast<uint16_t>((_control & controlBackgroundTable) ? 0x1000u : 0x0000u);
    const auto fineY = static_cast<uint16_t>((_scroll.v >> 12) & 7u);
    switch ((_dot - 1) % 8) {
    case 0:
        loadShifters();
        _nextTile = readVram(static_cast<uint16_t>(0x2000u | (_scroll.v & 0x0fffu)));
        break;
    case 2: _nextAttribute = attributeQuadrant(readVram(attributeAddress(_scroll.v)), _scroll.v); break;
    case 4: _nextLow = readVram(static_cast<uint16_t>(patternBase + _nextTile * 16u + fineY)); break;
    case 6: _nextHigh = readVram(static_cast<uint16_t>(patternBase + _nextTile * 16u + fineY + 8u)); break;
    case 7: _scroll.v = incrementCoarseX(_scroll.v); break;
    default: break;
    }
}

void NesPpu::renderDot() {
    const bool preRender = _scanline == _lines - 1;
    if (_scanline == vblankLine && _dot == 1) startVblank();
    if (preRender && _dot == 1) _status = static_cast<uint8_t>(_status & 0x1fu); // Vblank, sprite 0, overflow.

    if (renderingLine() && renderingEnabled()) {
        if ((_dot >= 2 && _dot <= 257) || (_dot >= 322 && _dot <= 337)) {
            if (_mask & maskBackground) {
                _patternLow = static_cast<uint16_t>(_patternLow << 1);
                _patternHigh = static_cast<uint16_t>(_patternHigh << 1);
                _attributeLow = static_cast<uint16_t>(_attributeLow << 1);
                _attributeHigh = static_cast<uint16_t>(_attributeHigh << 1);
            }
        }
        if ((_dot >= 1 && _dot <= 256) || (_dot >= 321 && _dot <= 336)) fetchBackground();
        if (_dot == 256) _scroll.v = incrementFineY(_scroll.v);
        if (_dot == 257) {
            loadShifters();
            _scroll.v = copyHorizontal(_scroll.v, _scroll.t);
        }
        if (_dot == 337 || _dot == 339) readVram(static_cast<uint16_t>(0x2000u | (_scroll.v & 0x0fffu))); // Dummy.
        if (preRender && _dot >= 280 && _dot <= 304) _scroll.v = copyVertical(_scroll.v, _scroll.t);
    }
    if (_scanline < visibleLines && _dot >= 1 && _dot <= 256) outputPixel();
}

void NesPpu::outputPixel() {
    const int x = _dot - 1;
    uint8_t colour;
    if (!renderingEnabled()) {
        // Backdrop, or the palette entry v points at ("background palette hack").
        const auto v = static_cast<uint16_t>(_scroll.v & 0x3fffu);
        colour = readPalette(v >= 0x3f00 ? v : 0x3f00);
    } else {
        uint8_t pixel = 0, palette = 0;
        if ((_mask & maskBackground) && (x >= 8 || (_mask & maskBackgroundLeft))) {
            const auto bit = static_cast<uint16_t>(0x8000u >> _scroll.x);
            pixel = static_cast<uint8_t>(((_patternHigh & bit) ? 2u : 0u) | ((_patternLow & bit) ? 1u : 0u));
            palette = static_cast<uint8_t>(((_attributeHigh & bit) ? 2u : 0u) | ((_attributeLow & bit) ? 1u : 0u));
        }
        colour = readPalette(pixel == 0 ? 0x3f00 : static_cast<uint16_t>(0x3f00u + palette * 4u + pixel));
    }
    const auto offset = static_cast<std::size_t>(_scanline * ScreenFrames::width + x);
    _working[offset] = colour;
    _frames.scanline(static_cast<std::size_t>(_scanline))[static_cast<std::size_t>(x)] = nesRgbPalette()[colour];
}

void NesPpu::startVblank() {
    _status = static_cast<uint8_t>(_status | statusVblank);
    // Publish exactly once per finished picture, from the PPU's own timing.
    _completed = _working;
    _frames.publish();
}

void NesPpu::advance() {
    const bool preRender = _scanline == _lines - 1;
    // NTSC: with rendering on, odd frames skip the pre-render line's last dot.
    if (preRender && _dot == 339 && _oddFrame && _oddFrameSkip && renderingEnabled()) {
        _dot = 340;
    }
    if (++_dot < dotsPerLine) return;
    _dot = 0;
    if (++_scanline < _lines) return;
    _scanline = 0;
    _oddFrame = !_oddFrame;
}
} // namespace matnes
