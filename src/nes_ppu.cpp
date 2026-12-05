#include "nes_ppu.h"

#include <algorithm>
#include <memory>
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
constexpr uint8_t maskSpritesLeft = 0x04;
constexpr uint8_t maskSprites = 0x10;
constexpr uint8_t statusSpriteZero = 0x40;
constexpr uint8_t statusOverflow = 0x20;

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
            // Colour burst reference: hue 8 sits at phase 0; 3.9 phases aligns
            // the decoded hues with the reference colours (red $16, green $1A, blue $01).
            const double angle = std::numbers::pi * (phase + 3.9) / 6.0;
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
    _pal = timing.region == Region::Pal;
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
    if (address < 0x3f00) {
        if (_mapperNametables) {
            if (const auto value = _cartridge->nametableRead(static_cast<uint16_t>(0x2000u | (address & 0x0fffu)))) return *value;
        }
        return _ciram[ciramOffset(address)];
    }
    return readPalette(address);
}

void NesPpu::refreshWindows() {
    _windowGeneration = *_mapGeneration;
    for (unsigned i = 0; i < 8; ++i) _chrWindows[i] = _cartridge->chrWindow(static_cast<uint16_t>(i * 0x400u));
    for (unsigned i = 0; i < 4; ++i)
        _nametableOffsets[i] = static_cast<uint16_t>(_cartridge->ciramPage(static_cast<uint16_t>(0x2000u + i * 0x400u)) * 0x400u);
}

void NesPpu::useCartridge(Cartridge &cartridge) {
    _cartridge = &cartridge;
    _chrWindows = {};
    _mapGeneration = cartridge.mappingFollowsWrites() ? &cartridge.mapGeneration() : nullptr;
    _watchAddress = cartridge.watchesPpuAddress();
    _mapperNametables = cartridge.mapsNametables();
    if (_mapGeneration) refreshWindows();
}

uint8_t NesPpu::readVram(uint16_t address, bool report) {
    address &= 0x3fffu;
    if (!_cartridge) throw std::logic_error("PPU has no cartridge attached");
    // A bank switch mid-frame takes effect on the next fetch: the windows
    // are refreshed whenever the cartridge's mapping may have changed.
    if (_mapGeneration && *_mapGeneration != _windowGeneration) refreshWindows();
    if (_watchAddress && report) _cartridge->ppuAddress(address);
    if (address < 0x2000) {
        if (const uint8_t *window = _chrWindows[address >> 10]) return window[address & 0x3ffu];
        return _cartridge->ppuRead(address).value_or(0);
    }
    if (address < 0x3f00) {
        if (_mapGeneration) return _ciram[_nametableOffsets[(address >> 10) & 3u] + (address & 0x3ffu)];
        if (_mapperNametables) {
            if (const auto value = _cartridge->nametableRead(static_cast<uint16_t>(0x2000u | (address & 0x0fffu)))) return *value;
        }
        return _ciram[ciramOffset(address)];
    }
    return readPalette(address);
}

void NesPpu::writeVram(uint16_t address, uint8_t value) {
    address &= 0x3fffu;
    if (!_cartridge) throw std::logic_error("PPU has no cartridge attached");
    if (_watchAddress) _cartridge->ppuAddress(address);
    if (address < 0x2000) {
        _cartridge->ppuWrite(address, value);
    } else if (address < 0x3f00) {
        if (_mapperNametables && _cartridge->nametableWrite(static_cast<uint16_t>(0x2000u | (address & 0x0fffu)), value)) return;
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
    // Outside rendering the address bus follows v (MMC3 sees A12 move).
    if (_watchAddress) _cartridge->ppuAddress(static_cast<uint16_t>(_scroll.v & 0x3fffu));
}

void NesPpu::writeRegister(uint8_t index, uint8_t value) {
    sync();
    refreshLatch(value, 0xffu); // Writes drive every bit.
    switch (index & 7u) {
    case 0:
        _control = value;
        _scroll = writeControl(_scroll, value);
        break;
    case 1: _mask = value; break;
    case 2: break; // PPUSTATUS is read-only; only the latch is driven.
    case 3: _oamAddress = value; break;
    case 4:
        if ((renderingEnabled() && renderingLine()) || oamRefreshLine()) {
            // OAM is busy (rendering, or the 2C07's forced refresh): the write is
            // lost and only the high six address bits advance.
            _oamAddress = static_cast<uint8_t>(_oamAddress + 4u);
        } else {
            _oam[_oamAddress++] = value;
        }
        break;
    case 5: _scroll = writeScroll(_scroll, value); break;
    case 6:
        _scroll = writeAddress(_scroll, value);
        if (_watchAddress && !_scroll.w && !(renderingEnabled() && renderingLine()))
            _cartridge->ppuAddress(static_cast<uint16_t>(_scroll.v & 0x3fffu));
        break;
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
    return static_cast<uint8_t>(readPalette(address) | (latch() & 0xc0u));
}

uint8_t NesPpu::latch() const {
    const uint64_t now = _frames.number();
    uint8_t alive = 0;
    for (unsigned bit = 0; bit < 8; ++bit) {
        if (now - _latchStamp[bit] < static_cast<uint64_t>(latchDecayFrames())) alive = static_cast<uint8_t>(alive | (1u << bit));
    }
    return static_cast<uint8_t>(_ioLatch & alive);
}

void NesPpu::refreshLatch(uint8_t value, uint8_t bits) {
    // Bits that are not driven keep their (possibly decayed) value and age.
    _ioLatch = static_cast<uint8_t>((latch() & ~bits) | (value & bits));
    const uint64_t now = _frames.number();
    for (unsigned bit = 0; bit < 8; ++bit) {
        if (bits & (1u << bit)) _latchStamp[bit] = now;
    }
}

uint8_t NesPpu::readRegister(uint8_t index) {
    sync();
    uint8_t value = latch();
    uint8_t driven = 0; // Bits this read drives onto the latch.
    switch (index & 7u) {
    case 2:
        value = statusRead();
        driven = 0xe0u; // The low five bits come from the latch.
        // Read just before 241:1 (the next dot sets the flag): this frame's
        // flag and NMI are suppressed.
        if (_scanline == vblankLine && _dot == 1) _suppressVblank = true;
        _status = static_cast<uint8_t>(_status & ~statusVblank);
        _scroll.w = false;
        break;
    case 4:
        value = _oam[_oamAddress];
        if ((_oamAddress & 3u) == 2u) value = static_cast<uint8_t>(value & 0xe3u); // Unimplemented attribute bits.
        driven = 0xffu;
        break;
    case 7: {
        value = _dataReadCooldown > 0 ? _lastDataValue : dataRead();
        _lastDataValue = value;
        _dataReadCooldown = 6;
        const auto address = static_cast<uint16_t>(_scroll.v & 0x3fffu);
        driven = address < 0x3f00 ? 0xffu : 0x3fu; // Palette: the top two bits are the latch.
        // A palette read refills the buffer from the nametable underneath.
        _readBuffer = readVram(address < 0x3f00 ? address : static_cast<uint16_t>(address - 0x1000u));
        incrementAfterData();
        break;
    }
    default: break; // Write-only registers return the latch and refresh nothing.
    }
    refreshLatch(value, driven);
    return value;
}

std::optional<uint8_t> NesPpu::peekRegister(uint8_t index) const {
    syncView();
    switch (index & 7u) {
    case 2: return statusRead();
    case 4:
        return (_oamAddress & 3u) == 2u ? static_cast<uint8_t>(_oam[_oamAddress] & 0xe3u) : _oam[_oamAddress];
    case 7: return _dataReadCooldown > 0 ? _lastDataValue : dataRead();
    default: return latch();
    }
}

// ---- Raster -----------------------------------------------------------------

bool NesPpu::oamRefreshLine() const {
    // 2C07: OAM refresh is forced from 24 lines after vblank start (265..310),
    // whether or not rendering is enabled.
    return _pal && _scanline >= 265 && _scanline <= 310;
}

void NesPpu::evaluateSprites() {
    const unsigned height = (_control & 0x20u) ? 16u : 8u;
    const auto inRange = [&](uint8_t y) {
        const int row = _scanline - y;
        return row >= 0 && row < static_cast<int>(height);
    };
    _pendingCount = 0;
    unsigned n = 0;
    for (; n < 64 && _pendingCount < 8; ++n) {
        const auto base = static_cast<std::size_t>(n * 4u);
        if (!inRange(_oam[base])) continue;
        _pendingIndex[_pendingCount] = static_cast<uint8_t>(n);
        _pending[_pendingCount++] = {_oam[base], _oam[base + 1], _oam[base + 2], _oam[base + 3], n == 0};
    }
    _extraPendingCount = 0;
    if (!_spriteLimit && _pendingCount == 8) {
        // Drawing only: every further in-range sprite, in OAM order.
        for (unsigned k = n; k < 64; ++k) {
            const auto base = static_cast<std::size_t>(k * 4u);
            if (!inRange(_oam[base])) continue;
            _extraIndex[_extraPendingCount] = static_cast<uint8_t>(k);
            _extraPending[_extraPendingCount++] = {_oam[base], _oam[base + 1], _oam[base + 2], _oam[base + 3], false};
        }
    }
    if (_pendingCount == 8) {
        // Overflow search with the hardware's diagonal bug: m advances with n.
        unsigned m = 0;
        for (; n < 64; ++n) {
            if (inRange(_oam[n * 4u + m])) {
                _status = static_cast<uint8_t>(_status | statusOverflow);
                break;
            }
            m = (m + 1u) & 3u;
        }
    }
}

// Called on dot 263 + 8 * slot: both pattern bytes at once, at the time an
// A12-watching mapper (MMC3) sees the sprite table's address rise (blargg
// mmc3_test 4-scanline_timing); the bytes are only used from dot 321.
void NesPpu::fetchSprite(unsigned slot) {
    if (_watchAddress) _cartridge->ppuSpriteFetch(true);
    fetchSpritePattern(slot);
    if (_watchAddress) _cartridge->ppuSpriteFetch(false);
}

void NesPpu::fetchSpritePattern(unsigned slot) {
    // Empty slots still fetch (tile $FF), so a mapper sees all eight fetches.
    if (slot >= _pendingCount) {
        readVram(spritePatternAddress(_control, 0xff, 0, 0));
        readVram(static_cast<uint16_t>(spritePatternAddress(_control, 0xff, 0, 0) + 8u));
        return;
    }
    const Pending &p = _pending[slot];
    const auto row = static_cast<unsigned>(_scanline - p.y);
    const uint16_t address = spritePatternAddress(_control, p.tile, p.attributes, row);
    uint8_t low = readVram(address);
    uint8_t high = readVram(static_cast<uint16_t>(address + 8u));
    if (_observer) reportSprite(_pendingIndex[slot], p.y, p.tile, p.attributes, p.x, row, low, high);
    if (p.attributes & 0x40u) {
        low = reverseBits(low);
        high = reverseBits(high);
    }
    _nextSprites[slot] = {p.x, p.attributes, low, high, p.zero};
}

void NesPpu::reportSprite(uint8_t index, uint8_t y, uint8_t tile, uint8_t attributes, uint8_t x, unsigned row,
                          uint8_t low, uint8_t high) const {
    const PpuObserver::SpriteRow report{index, y, tile, attributes, x, static_cast<uint8_t>(row),
                                        static_cast<uint8_t>((_control & 0x20u) ? 16 : 8), low, high};
    _observer->spriteRow(*this, _scanline, report);
}

void NesPpu::clockDot(Cartridge &cartridge) {
    if (!_cartridge) useCartridge(cartridge);
    sync();
    stepDot();
}

void NesPpu::stepDot() {
    if (_dataReadCooldown > 0) --_dataReadCooldown;
    renderDot();
    advance();
}

unsigned NesPpu::clockDots(Cartridge &cartridge, unsigned count) {
    if (!_cartridge) useCartridge(cartridge);
    // Defer dots while the NMI output cannot change: it is constant between
    // these live points (register access, which can change it, syncs first):
    // 241/1 sets the flag and publishes the picture, the output rises
    // nmiDelayDots later, pre-render dot 1 clears it, and from pre-render
    // dot 338 the odd-frame skip breaks the linear dot count.
    const uint32_t next = static_cast<uint32_t>(_scanline * dotsPerLine + _dot); // Next dot to run.
    const uint32_t end = next + _pendingDots + count;
    const uint32_t vblankStart = static_cast<uint32_t>(vblankLine * dotsPerLine + 1);
    // A mapper watching the PPU address bus (MMC3 IRQ) needs every fetch at
    // its own CPU cycle: no deferral.
    if (_watchAddress) {
        sync();
        unsigned levels = 0;
        for (unsigned dot = 0; dot < count; ++dot) {
            stepDot();
            if (nmiAsserted()) levels |= 1u << dot;
        }
        return levels;
    }
    const uint32_t preRender = static_cast<uint32_t>((_lines - 1) * dotsPerLine);
    if (end <= vblankStart || (next >= vblankStart + nmiDelayDots + 1 && end <= preRender + 1) ||
        (next >= preRender + 2 && end <= preRender + 338)) {
        _pendingDots += count;
        return nmiAsserted() ? (1u << count) - 1u : 0u;
    }
    sync();
    unsigned levels = 0;
    for (unsigned dot = 0; dot < count; ++dot) {
        stepDot();
        if (nmiAsserted()) levels |= 1u << dot;
    }
    return levels;
}

void NesPpu::catchUp() {
    while (_pendingDots != 0) {
        if (_dot == 1 && _pendingDots >= 256 && _scanline < visibleLines && renderingEnabled()) {
            renderVisibleSpan();
            _pendingDots -= 256;
        } else if (_dot == 257 && _pendingDots >= 84 && _scanline < visibleLines && renderingEnabled()) {
            renderLineTail();
            _pendingDots -= 84;
        } else if ((_scanline > vblankLine && _scanline < _lines - 1) || (_scanline == vblankLine && _dot >= 2)) {
            // Idle vblank dots up to the pre-render line: only counters move.
            const uint32_t here = static_cast<uint32_t>(_scanline * dotsPerLine + _dot);
            const uint32_t steps = std::min(_pendingDots, static_cast<uint32_t>((_lines - 1) * dotsPerLine) - here);
            if (_status & statusVblank) _vblankAge += steps;
            _dataReadCooldown = static_cast<uint8_t>(_dataReadCooldown > steps ? _dataReadCooldown - steps : 0);
            _lineSpriteCount = 0; // Dot 321 of a non-rendering line (already 0 after line 240).
            _extraLineCount = 0;
            _scanline = static_cast<int>((here + steps) / dotsPerLine);
            _dot = static_cast<int>((here + steps) % dotsPerLine);
            _pendingDots -= steps;
        } else {
            stepDot();
            --_pendingDots;
        }
    }
}

// Dots 1-256 of a visible line with rendering on: exactly what renderDot()
// and advance() do there (shift, fetch, fine Y at 256, pixel), without the
// per-dot range checks for the other parts of the line.
void NesPpu::renderVisibleSpan() {
    if (_captureBackground) {
        renderVisibleSpanAs<true>();
    } else {
        renderVisibleSpanAs<false>();
    }
}

template <bool Capture> void NesPpu::renderVisibleSpanAs() {
    if constexpr (Capture) _lineStartV = _scroll.v;
    _spriteRowUsed = (_mask & maskSprites) && (_lineSpriteCount != 0 || _extraLineCount != 0);
    if (_spriteRowUsed) buildSpriteRow();
    const bool shiftBackground = (_mask & maskBackground) != 0;
    const bool vblank = (_status & statusVblank) != 0;
    for (int dot = 1; dot <= 256; ++dot) {
        _dot = dot;
        if (_dataReadCooldown > 0) --_dataReadCooldown;
        if (vblank) ++_vblankAge;
        if (dot >= 2 && shiftBackground) {
            _patternLow = static_cast<uint16_t>(_patternLow << 1);
            _patternHigh = static_cast<uint16_t>(_patternHigh << 1);
            _attributeLow = static_cast<uint16_t>(_attributeLow << 1);
            _attributeHigh = static_cast<uint16_t>(_attributeHigh << 1);
        }
        fetchBackground();
        if (dot == 256) _scroll.v = incrementFineY(_scroll.v);
        spanPixel<Capture>(dot - 1);
    }
    if constexpr (Capture) _observer->backgroundLine(*this, _scanline, _backgroundLine.data(), _lineStartV, _scroll.x);
    _dot = 257;
}

// The line's sprites cannot change inside a span (they are loaded at dot
// 321; register writes sync first), so the sprite layer is resolved once:
// per x the first opaque sprite in OAM order, then the extra sprites of the
// limit-off option, exactly as outputPixel() picks them per pixel.
void NesPpu::buildSpriteRow() {
    _spriteRow.fill(SpriteDot{});
    const auto place = [this](const LineSprite &sprite, bool zero) {
        for (unsigned column = 0; column < 8; ++column) {
            const unsigned x = sprite.x + column;
            if (x > 255) break;
            SpriteDot &dot = _spriteRow[x];
            if (dot.value != 0) continue;
            const unsigned bit = 7u - column;
            const auto value = static_cast<uint8_t>((((sprite.high >> bit) & 1u) << 1) | ((sprite.low >> bit) & 1u));
            if (value == 0) continue;
            dot = {value, static_cast<uint8_t>(4u + (sprite.attributes & 3u)), (sprite.attributes & 0x20u) != 0, zero};
        }
    };
    for (std::size_t i = 0; i < _lineSpriteCount; ++i) place(_lineSprites[i], _lineSprites[i].zero);
    for (std::size_t i = 0; i < _extraLineCount; ++i) place(_extraLine[i], false);
}

// outputPixel() for a span (rendering on, sprite row built by renderVisibleSpan).
template <bool Capture> inline void NesPpu::spanPixel(int x) {
    uint8_t pixel = 0, palette = 0;
    const bool background = (_mask & maskBackground) && (x >= 8 || (_mask & maskBackgroundLeft));
    if (background) {
        const auto bit = static_cast<uint16_t>(0x8000u >> _scroll.x);
        pixel = static_cast<uint8_t>(((_patternHigh & bit) ? 2u : 0u) | ((_patternLow & bit) ? 1u : 0u));
        palette = static_cast<uint8_t>(((_attributeHigh & bit) ? 2u : 0u) | ((_attributeLow & bit) ? 1u : 0u));
    }
    if constexpr (Capture) {
        _backgroundLine[static_cast<std::size_t>(x)] =
            background ? readPalette(pixel == 0 ? 0x3f00 : static_cast<uint16_t>(0x3f00u + palette * 4u + pixel)) : 0xffu;
    }
    SpriteDot sprite{};
    if (_spriteRowUsed && (x >= 8 || (_mask & maskSpritesLeft))) sprite = _spriteRow[static_cast<std::size_t>(x)];
    if (sprite.zero && pixel != 0 && x != 255 && !(_status & statusSpriteZero)) {
        _status = static_cast<uint8_t>(_status | statusSpriteZero);
        _spriteZeroHitDot = static_cast<uint32_t>(_scanline * dotsPerLine + _dot);
    }
    uint8_t colour;
    if (sprite.value != 0 && (!sprite.behind || pixel == 0)) {
        colour = readPalette(static_cast<uint16_t>(0x3f00u + sprite.palette * 4u + sprite.value));
    } else {
        colour = readPalette(pixel == 0 ? 0x3f00 : static_cast<uint16_t>(0x3f00u + palette * 4u + pixel));
    }
    _working[static_cast<std::size_t>(_scanline * ScreenFrames::width + x)] = colour;
}

void NesPpu::transferLineSprites() {
    _lineSprites = _nextSprites;
    _lineSpriteCount = _pendingCount;
    _extraLineCount = 0;
    for (std::size_t i = 0; i < _extraPendingCount; ++i) {
        const Pending &p = _extraPending[i];
        const auto row = static_cast<unsigned>(_scanline - p.y);
        const uint16_t address = spritePatternAddress(_control, p.tile, p.attributes, row);
        uint8_t low = peekVram(address), high = peekVram(static_cast<uint16_t>(address + 8u));
        if (_observer) reportSprite(_extraIndex[i], p.y, p.tile, p.attributes, p.x, row, low, high);
        if (p.attributes & 0x40u) {
            low = reverseBits(low);
            high = reverseBits(high);
        }
        _extraLine[_extraLineCount++] = {p.x, p.attributes, low, high, false};
    }
}

// Dots 257-340 of a visible line with rendering on, as renderDot() runs
// them one by one; ends at dot 0 of the next line.
void NesPpu::renderLineTail() {
    const bool shiftBackground = (_mask & maskBackground) != 0;
    const auto shift = [this] {
        _patternLow = static_cast<uint16_t>(_patternLow << 1);
        _patternHigh = static_cast<uint16_t>(_patternHigh << 1);
        _attributeLow = static_cast<uint16_t>(_attributeLow << 1);
        _attributeHigh = static_cast<uint16_t>(_attributeHigh << 1);
    };
    _dot = 257;
    if (shiftBackground) shift();
    loadShifters();
    _scroll.v = copyHorizontal(_scroll.v, _scroll.t);
    evaluateSprites();
    _oamAddress = 0; // Held at 0 through dot 320.
    for (unsigned slot = 0; slot < 8; ++slot) {
        _dot = static_cast<int>(263 + 8 * slot);
        fetchSprite(slot);
    }
    for (int dot = 321; dot <= 336; ++dot) {
        _dot = dot;
        if (dot >= 322 && shiftBackground) shift();
        fetchBackground();
        if (dot == 321) transferLineSprites();
    }
    _dot = 337;
    if (shiftBackground) shift();
    readVram(static_cast<uint16_t>(0x2000u | (_scroll.v & 0x0fffu))); // Dummy.
    _dot = 339;
    readVram(static_cast<uint16_t>(0x2000u | (_scroll.v & 0x0fffu)));
    _dataReadCooldown = static_cast<uint8_t>(_dataReadCooldown > 84 ? _dataReadCooldown - 84 : 0);
    if (_status & statusVblank) _vblankAge += 84;
    _dot = 0;
    ++_scanline; // A visible line is never the last one.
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
    // The pattern-low fetch does not report its address to an A12-watching
    // mapper; the high fetch two dots later (same table, same A12) does: this
    // is where MMC3 sees the rise (blargg mmc3_test 4-scanline_timing).
    case 4: _nextLow = readVram(static_cast<uint16_t>(patternBase + _nextTile * 16u + fineY), false); break;
    case 6: _nextHigh = readVram(static_cast<uint16_t>(patternBase + _nextTile * 16u + fineY + 8u)); break;
    case 7: _scroll.v = incrementCoarseX(_scroll.v); break;
    default: break;
    }
}

void NesPpu::renderDot() {
    const bool preRender = _scanline == _lines - 1;
    if (_status & statusVblank) ++_vblankAge;
    if (_scanline == vblankLine && _dot == 1) startVblank();
    if (preRender && _dot == 1) {
        _status = static_cast<uint8_t>(_status & 0x1fu); // Vblank, sprite 0, overflow.
        _spriteZeroHitDot.reset();
    }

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

        // Sprites for the next line: evaluate (visible lines only; the
        // pre-render line selects none, so line 0 never shows sprites), then
        // one pattern fetch pair per slot on dots 257-320 with OAMADDR held at 0.
        if (_dot == 257) {
            if (preRender) {
                _pendingCount = 0;
            } else {
                evaluateSprites();
            }
        }
        if (_dot >= 257 && _dot <= 320) {
            _oamAddress = 0;
            if ((_dot - 257) % 8 == 6) fetchSprite(static_cast<unsigned>(_dot - 257) / 8u); // See fetchSprite.
        }
        if (_dot == 321) transferLineSprites();
    } else if (_dot == 321) {
        _lineSpriteCount = 0; // Rendering off: nothing carried to the next line.
        _extraLineCount = 0;
    }
    if (_scanline < visibleLines && _dot >= 1 && _dot <= 256) outputPixel();
}

void NesPpu::outputPixel() {
    const int x = _dot - 1;
    uint8_t colour;
    if (_captureBackground) captureBackgroundPixel(x);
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
        // First opaque sprite in OAM order wins among sprites.
        uint8_t spritePixel = 0, spritePalette = 0;
        bool behind = false, zero = false;
        if ((_mask & maskSprites) && (x >= 8 || (_mask & maskSpritesLeft))) {
            for (std::size_t i = 0; i < _lineSpriteCount; ++i) {
                const LineSprite &sprite = _lineSprites[i];
                const int column = x - sprite.x;
                if (column < 0 || column > 7) continue;
                const unsigned bit = 7u - static_cast<unsigned>(column);
                const auto value = static_cast<uint8_t>((((sprite.high >> bit) & 1u) << 1) | ((sprite.low >> bit) & 1u));
                if (value == 0) continue;
                spritePixel = value;
                spritePalette = static_cast<uint8_t>(4u + (sprite.attributes & 3u));
                behind = (sprite.attributes & 0x20u) != 0;
                zero = sprite.zero;
                break;
            }
            // Limit off: sprites after the eighth, lower priority, never sprite 0.
            for (std::size_t i = 0; spritePixel == 0 && i < _extraLineCount; ++i) {
                const LineSprite &sprite = _extraLine[i];
                const int column = x - sprite.x;
                if (column < 0 || column > 7) continue;
                const unsigned bit = 7u - static_cast<unsigned>(column);
                const auto value = static_cast<uint8_t>((((sprite.high >> bit) & 1u) << 1) | ((sprite.low >> bit) & 1u));
                if (value == 0) continue;
                spritePixel = value;
                spritePalette = static_cast<uint8_t>(4u + (sprite.attributes & 3u));
                behind = (sprite.attributes & 0x20u) != 0;
            }
        }
        // Sprite 0 hit: opaque sprite-0 pixel over an opaque background pixel,
        // never at x = 255; left clipping already removed clipped pixels.
        if (zero && spritePixel != 0 && pixel != 0 && x != 255 && !(_status & statusSpriteZero)) {
            _status = static_cast<uint8_t>(_status | statusSpriteZero);
            _spriteZeroHitDot = static_cast<uint32_t>(_scanline * dotsPerLine + _dot);
        }
        if (spritePixel != 0 && (!behind || pixel == 0)) {
            colour = readPalette(static_cast<uint16_t>(0x3f00u + spritePalette * 4u + spritePixel));
        } else {
            colour = readPalette(pixel == 0 ? 0x3f00 : static_cast<uint16_t>(0x3f00u + palette * 4u + pixel));
        }
    }
    const auto offset = static_cast<std::size_t>(_scanline * ScreenFrames::width + x);
    _working[offset] = colour; // RGB is produced once per picture in startVblank().
}

// Slow-path twin of spanPixel's capture, one dot at a time.
void NesPpu::captureBackgroundPixel(int x) {
    if (x == 0) _lineStartV = _scroll.v;
    uint8_t colour = 0xffu;
    if (renderingEnabled() && (_mask & maskBackground) && (x >= 8 || (_mask & maskBackgroundLeft))) {
        const auto bit = static_cast<uint16_t>(0x8000u >> _scroll.x);
        const auto pixel = static_cast<uint8_t>(((_patternHigh & bit) ? 2u : 0u) | ((_patternLow & bit) ? 1u : 0u));
        const auto palette = static_cast<uint8_t>(((_attributeHigh & bit) ? 2u : 0u) | ((_attributeLow & bit) ? 1u : 0u));
        colour = readPalette(pixel == 0 ? 0x3f00 : static_cast<uint16_t>(0x3f00u + palette * 4u + pixel));
    }
    _backgroundLine[static_cast<std::size_t>(x)] = colour;
    if (x == 255) _observer->backgroundLine(*this, _scanline, _backgroundLine.data(), _lineStartV, _scroll.x);
}

void NesPpu::startVblank() {
    if (!_suppressVblank) {
        _status = static_cast<uint8_t>(_status | statusVblank);
        _vblankAge = 0;
    }
    _suppressVblank = false;
    // Publish exactly once per finished picture, from the PPU's own timing.
    // Palette indices become RGB here, once per picture (H: cheaper than per dot).
    _completed = _working;
    const auto &rgb = nesRgbPalette();
    for (std::size_t y = 0; y < ScreenFrames::height; ++y) {
        auto line = _frames.scanline(y);
        const uint8_t *indices = _working.data() + y * ScreenFrames::width;
        for (std::size_t x = 0; x < ScreenFrames::width; ++x) line[x] = rgb[indices[x] & 0x3fu];
    }
    _frames.publish();
    if (_observer) _observer->picture(*this);
}

void NesPpu::advance() {
    const bool preRender = _scanline == _lines - 1;
    // NTSC: with rendering on, odd frames skip the pre-render line's last dot.
    // The decision samples PPUMASK one dot earlier, at 338 (ppu_vbl_nmi 10:
    // 337 skips too soon, 339 too late); the skipped dot is 340.
    if (preRender && _dot == 338) _skipDot = _oddFrame && _oddFrameSkip && renderingEnabled();
    if (preRender && _dot == 339 && _skipDot) {
        _skipDot = false;
        _dot = 340;
    }
    if (++_dot < dotsPerLine) return;
    _dot = 0;
    if (++_scanline < _lines) return;
    _scanline = 0;
    _oddFrame = !_oddFrame;
}
void NesPpu::saveState(StateWriter &out) const {
    syncView();
    out.u16(_scroll.v);
    out.u16(_scroll.t);
    out.u8(_scroll.x);
    out.boolean(_scroll.w);
    out.u8(_control);
    out.u8(_mask);
    out.u8(_status);
    out.u8(_oamAddress);
    out.u8(_readBuffer);
    out.u8(_ioLatch);
    for (const uint64_t stamp : _latchStamp) out.u64(stamp);
    out.bytes(_oam);
    out.bytes(_palette);
    out.bytes(_ciram);
    out.i32(_lines);
    out.boolean(_oddFrameSkip);
    out.i32(_scanline);
    out.i32(_dot);
    out.boolean(_oddFrame);
    out.u8(_nextTile);
    out.u8(_nextAttribute);
    out.u8(_nextLow);
    out.u8(_nextHigh);
    out.u16(_patternLow);
    out.u16(_patternHigh);
    out.u16(_attributeLow);
    out.u16(_attributeHigh);
    for (const auto &sprite : _pending) {
        out.u8(sprite.y);
        out.u8(sprite.tile);
        out.u8(sprite.attributes);
        out.u8(sprite.x);
        out.boolean(sprite.zero);
    }
    out.u8(static_cast<uint8_t>(_pendingCount));
    for (const auto *sprites : {&_nextSprites, &_lineSprites}) {
        for (const auto &sprite : *sprites) {
            out.u8(sprite.x);
            out.u8(sprite.attributes);
            out.u8(sprite.low);
            out.u8(sprite.high);
            out.boolean(sprite.zero);
        }
    }
    out.u8(static_cast<uint8_t>(_lineSpriteCount));
    out.boolean(_spriteZeroHitDot.has_value());
    out.u32(_spriteZeroHitDot.value_or(0));
    out.boolean(_pal);
    out.boolean(_skipDot);
    out.u32(_vblankAge);
    out.boolean(_suppressVblank);
    out.u8(_dataReadCooldown);
    out.u8(_lastDataValue);
    out.bytes(_working);
    out.bytes(_completed);
    out.u64(_frames.number());
}

void NesPpu::loadState(StateReader &in) {
    // Parse into a scratch copy of the plain state first; the machine stays
    // untouched if anything is malformed.
    auto next = std::make_unique<NesPpu>(*this);
    next->_pendingDots = 0; // A savestate is always taken after a catch-up.
    next->_scroll.v = StateReader::bounded<uint16_t>(in.u16(), 0x7fff, "PPU v");
    next->_scroll.t = StateReader::bounded<uint16_t>(in.u16(), 0x7fff, "PPU t");
    next->_scroll.x = StateReader::bounded<uint8_t>(in.u8(), 7, "PPU fine x");
    next->_scroll.w = in.boolean();
    next->_control = in.u8();
    next->_mask = in.u8();
    next->_status = in.u8();
    next->_oamAddress = in.u8();
    next->_readBuffer = in.u8();
    next->_ioLatch = in.u8();
    if (in.atLeast(6)) {
        for (auto &stamp : next->_latchStamp) stamp = in.u64();
    }
    in.bytes(next->_oam);
    in.bytes(next->_palette);
    in.bytes(next->_ciram);
    if (in.i32() != _lines) throw StateError("savestate PPU line count differs (region)");
    if (in.boolean() != _oddFrameSkip) throw StateError("savestate PPU odd-frame rule differs (region)");
    const int32_t scanline = in.i32();
    const int32_t dot = in.i32();
    if (scanline < 0 || scanline >= _lines || dot < 0 || dot >= dotsPerLine) {
        throw StateError("savestate value out of range: PPU raster position");
    }
    next->_scanline = scanline;
    next->_dot = dot;
    next->_oddFrame = in.boolean();
    next->_nextTile = in.u8();
    next->_nextAttribute = in.u8();
    next->_nextLow = in.u8();
    next->_nextHigh = in.u8();
    next->_patternLow = in.u16();
    next->_patternHigh = in.u16();
    next->_attributeLow = in.u16();
    next->_attributeHigh = in.u16();
    for (auto &sprite : next->_pending) {
        sprite.y = in.u8();
        sprite.tile = in.u8();
        sprite.attributes = in.u8();
        sprite.x = in.u8();
        sprite.zero = in.boolean();
    }
    next->_pendingCount = StateReader::bounded<uint8_t>(in.u8(), 8, "PPU pending sprites");
    for (auto *sprites : {&next->_nextSprites, &next->_lineSprites}) {
        for (auto &sprite : *sprites) {
            sprite.x = in.u8();
            sprite.attributes = in.u8();
            sprite.low = in.u8();
            sprite.high = in.u8();
            sprite.zero = in.boolean();
        }
    }
    next->_lineSpriteCount = StateReader::bounded<uint8_t>(in.u8(), 8, "PPU line sprites");
    const bool hasHit = in.boolean();
    const uint32_t hitDot = in.u32();
    next->_spriteZeroHitDot = hasHit ? std::optional<uint32_t>(hitDot) : std::nullopt;
    if (in.boolean() != _pal) throw StateError("savestate PPU region differs");
    next->_skipDot = in.boolean();
    next->_vblankAge = in.u32();
    next->_suppressVblank = in.boolean();
    // Version 4 has no $2007 read cooldown: no read in flight.
    next->_dataReadCooldown = in.atLeast(5) ? StateReader::bounded<uint8_t>(in.u8(), 6, "PPU $2007 read cooldown") : 0;
    next->_extraPendingCount = 0; // Drawing-only extras are not state; rebuilt next line.
    next->_extraLineCount = 0;
    next->_lastDataValue = in.atLeast(5) ? in.u8() : 0;
    in.bytes(next->_working);
    in.bytes(next->_completed);
    for (const auto *frame : {&next->_working, &next->_completed}) {
        for (const auto colour : *frame) {
            if (colour > 0x3f) throw StateError("savestate value out of range: PPU pixel colour");
        }
    }
    const uint64_t frames = in.u64();
    const auto &palette = nesRgbPalette();
    next->_frames.restore(frames, [&](bool completed, std::size_t i) {
        return palette[completed ? next->_completed[i] : next->_working[i]];
    });
    // Before version 6 there were no decay stamps: every latch bit counts as
    // just driven.
    if (!in.atLeast(6)) next->_latchStamp.fill(frames);
    *this = *next;
}
} // namespace matnes
