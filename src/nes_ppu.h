#pragma once

#include "machine_devices.h"
#include "screen_frames.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace matnes {
// Palette RAM index for a PPU address in $3F00..3FFF: 32 bytes, where
// $3F10/14/18/1C mirror $3F00/04/08/0C.
constexpr uint8_t paletteIndex(uint16_t address) {
    auto index = static_cast<uint8_t>(address & 0x1fu);
    if ((index & 0x13u) == 0x10u) index = static_cast<uint8_t>(index & 0x0fu);
    return index;
}

// Loopy scroll registers, https://www.nesdev.org/wiki/PPU_scrolling
struct PpuScroll {
    uint16_t v = 0; // Current VRAM address (15 bits).
    uint16_t t = 0; // Temporary VRAM address / top-left onscreen tile.
    uint8_t x = 0;  // Fine X scroll (3 bits).
    bool w = false; // First/second write toggle shared by $2005/$2006.
};

// $2005/$2006 writes as pure functions on the scroll state (tested directly).
constexpr PpuScroll writeScroll(PpuScroll s, uint8_t value) {
    if (!s.w) {
        s.t = static_cast<uint16_t>((s.t & ~0x001fu) | (value >> 3));
        s.x = static_cast<uint8_t>(value & 7u);
    } else {
        s.t = static_cast<uint16_t>((s.t & ~0x73e0u) | ((value & 7u) << 12) | ((value & 0xf8u) << 2));
    }
    s.w = !s.w;
    return s;
}
constexpr PpuScroll writeAddress(PpuScroll s, uint8_t value) {
    if (!s.w) {
        s.t = static_cast<uint16_t>((s.t & 0x00ffu) | ((value & 0x3fu) << 8)); // Bit 14 cleared.
    } else {
        s.t = static_cast<uint16_t>((s.t & 0xff00u) | value);
        s.v = s.t;
    }
    s.w = !s.w;
    return s;
}
constexpr PpuScroll writeControl(PpuScroll s, uint8_t value) {
    s.t = static_cast<uint16_t>((s.t & ~0x0c00u) | ((value & 3u) << 10));
    return s;
}

// Rendering-time scroll arithmetic on v (nesdev "PPU scrolling").
constexpr uint16_t incrementCoarseX(uint16_t v) {
    if ((v & 0x001fu) == 31u) return static_cast<uint16_t>((v & ~0x001fu) ^ 0x0400u);
    return static_cast<uint16_t>(v + 1u);
}
constexpr uint16_t incrementFineY(uint16_t v) {
    if ((v & 0x7000u) != 0x7000u) return static_cast<uint16_t>(v + 0x1000u);
    v = static_cast<uint16_t>(v & ~0x7000u);
    unsigned y = (v & 0x03e0u) >> 5;
    if (y == 29u) {
        y = 0;
        v ^= 0x0800u;
    } else if (y == 31u) {
        y = 0; // Attribute rows: wraps without switching nametable.
    } else {
        ++y;
    }
    return static_cast<uint16_t>((v & ~0x03e0u) | (y << 5));
}
constexpr uint16_t copyHorizontal(uint16_t v, uint16_t t) { return static_cast<uint16_t>((v & ~0x041fu) | (t & 0x041fu)); }
constexpr uint16_t copyVertical(uint16_t v, uint16_t t) { return static_cast<uint16_t>((v & ~0x7be0u) | (t & 0x7be0u)); }
constexpr uint16_t attributeAddress(uint16_t v) {
    return static_cast<uint16_t>(0x23c0u | (v & 0x0c00u) | ((v >> 4) & 0x38u) | ((v >> 2) & 0x07u));
}
// The 2-bit palette of the 16x16 quadrant that v's coarse X/Y lies in.
constexpr uint8_t attributeQuadrant(uint8_t attribute, uint16_t v) {
    const unsigned shift = ((v >> 4) & 4u) | (v & 2u);
    return static_cast<uint8_t>((attribute >> shift) & 3u);
}

// 64-entry RGB palette generated from an NTSC composite model (no palette file).
// Index: 6-bit PPU colour. Emphasis bits are not applied yet.
const std::array<ScreenFrames::Pixel, 64> &nesRgbPalette();

// One sprite selected for the next scanline (secondary OAM plus fetched row).
struct LineSprite {
    uint8_t x = 0;
    uint8_t attributes = 0;
    uint8_t low = 0;  // Pattern row, already horizontally flipped if requested.
    uint8_t high = 0;
    bool zero = false; // OAM sprite 0.
};

// Sprite pattern address for `row` (0..height-1, from the top of the sprite as
// stored, before vertical flip) of an OAM entry.
constexpr uint16_t spritePatternAddress(uint8_t control, uint8_t tile, uint8_t attributes, unsigned row) {
    const bool tall = (control & 0x20u) != 0;
    const unsigned height = tall ? 16u : 8u;
    if (attributes & 0x80u) row = height - 1u - row; // Vertical flip.
    if (!tall) return static_cast<uint16_t>(((control & 0x08u) ? 0x1000u : 0u) + tile * 16u + row);
    const unsigned table = (tile & 1u) ? 0x1000u : 0u;
    const unsigned top = tile & 0xfeu;
    return static_cast<uint16_t>(table + (top + (row >= 8u ? 1u : 0u)) * 16u + (row & 7u));
}
constexpr uint8_t reverseBits(uint8_t value) {
    value = static_cast<uint8_t>(((value & 0xf0u) >> 4) | ((value & 0x0fu) << 4));
    value = static_cast<uint8_t>(((value & 0xccu) >> 2) | ((value & 0x33u) << 2));
    return static_cast<uint8_t>(((value & 0xaau) >> 1) | ((value & 0x55u) << 1));
}

class NesPpu;

// Opt-in graphics analysis (matnes-check sprites/map, frontend dumps). With no
// observer attached the PPU only tests a null pointer per sprite fetch, per
// visible line and per picture; an observer never changes emulation.
class PpuObserver {
public:
    virtual ~PpuObserver() = default;
    // One sprite pattern row as fetched for the next line (scanline + 1):
    // `row` counts from the sprite's top as stored (before vertical flip);
    // low/high are the bytes read from CHR, before horizontal flip.
    struct SpriteRow {
        uint8_t index;      // OAM entry 0-63.
        uint8_t y, tile, attributes, x;
        uint8_t row;
        uint8_t height;     // 8 or 16.
        uint8_t low, high;
    };
    virtual void spriteRow(const NesPpu &, int /*scanline*/, const SpriteRow &) {}
    // Wanted background line: colour indices of the background layer only
    // (backdrop for transparent pixels, 0xFF where the background is hidden),
    // plus v and fine X as they were at dot 1 of that line.
    virtual bool wantsBackground() const { return false; }
    virtual void backgroundLine(const NesPpu &, int /*scanline*/, const uint8_t * /*colours256*/, uint16_t /*v*/,
                                uint8_t /*fineX*/) {}
    // A picture was completed (start of vblank).
    virtual void picture(const NesPpu &) {}
};

// The NES picture processing unit (2C02 NTSC / 2C07 PAL).
// C1: memory and CPU registers. C2: raster clock, vblank/NMI, background.
// C3: sprite evaluation, fetches, priority and sprite-0 hit.
class NesPpu final : public IPpu {
public:
    static constexpr int visibleLines = 240;
    static constexpr int vblankLine = 241;
    static constexpr int dotsPerLine = 341;

    // IPpu
    void attachCartridge(Cartridge &cartridge) override { useCartridge(cartridge); }
    void setTiming(const TimingProfile &timing) override;
    void clockDot(Cartridge &cartridge) override;
    // PI3 catch-up: on visible lines (0-239) dots are only counted and run
    // later in one batch (sync()). Nothing can observe or change the PPU in
    // between without passing through sync(): register access, mapper writes
    // (CpuIoMap), savestates and the accessors below all catch up first. The
    // NMI line cannot change on those lines, so the per-dot levels are exact.
    unsigned clockDots(Cartridge &cartridge, unsigned count) override;
    void sync() override {
        if (_pendingDots != 0) catchUp();
    }
    // NMI output = PPUCTRL.7 AND vblank, but only from the second dot after the
    // flag is set; a $2002 read inside that window clears the flag first, so
    // no NMI happens (nesdev "NMI" / ppu_vbl_nmi 05 and 06).
    bool nmiAsserted() const override {
        return (_status & 0x80u) && (_control & 0x80u) && _vblankAge >= nmiDelayDots;
    }
    static constexpr unsigned nmiDelayDots = 2;
    uint64_t frameNumber() const override { return _frames.number(); }
    void writeRegister(uint8_t index, uint8_t value) override;
    uint8_t readRegister(uint8_t index) override;
    std::optional<uint8_t> peekRegister(uint8_t index) const override;
    // ST1 savestates: every field below except the cartridge wiring; the RGB
    // frames are rebuilt from the index frames on load.
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;

    // Raster position of the next dot to run; the pre-render line is lines-1.
    int scanline() const { syncView(); return _scanline; }
    int dot() const { syncView(); return _dot; }
    bool oddFrame() const { syncView(); return _oddFrame; }
    int preRenderLine() const { return _lines - 1; }
    bool renderingEnabled() const { return (_mask & 0x18u) != 0; }

    // Completed pictures: RGBA for presentation, 6-bit colour indices for tests.
    const ScreenFrames &frames() const { return _frames; }
    using IndexFrame = std::array<uint8_t, ScreenFrames::width * ScreenFrames::height>;
    const IndexFrame &completedIndices() const { return _completed; }
    uint8_t completedIndex(int x, int y) const { return _completed[static_cast<std::size_t>(y * ScreenFrames::width + x)]; }

    // Side-effect-free views for tests and debugger panels (DBG1/DBG2).
    // PPU address space $0000..3FFF: CHR via mapper, CIRAM via mapper page, palette.
    uint8_t peekVram(uint16_t address) const;
    const PpuScroll &scroll() const { syncView(); return _scroll; }
    uint8_t control() const { return _control; }
    uint8_t mask() const { return _mask; }
    uint8_t status() const { syncView(); return _status; }
    uint8_t oamAddress() const { syncView(); return _oamAddress; }
    const std::array<uint8_t, 256> &oam() const { return _oam; }
    const std::array<uint8_t, 32> &paletteRam() const { return _palette; }
    const std::array<uint8_t, 2048> &ciram() const { return _ciram; }
    uint8_t readBuffer() const { return _readBuffer; }
    // The PPU-side data bus latch as a read would see it now (decayed bits 0).
    uint8_t ioLatch() const { syncView(); return latch(); }
    // Frames a latch bit holds its value without a refresh (about 600 ms).
    int latchDecayFrames() const { return _pal ? 30 : 36; }

    void setStatusForTest(uint8_t status) { sync(); _status = status; }
    // Drawing option, not hardware state: with the limit off every in-range
    // sprite is drawn, but evaluation, the $2002 overflow flag (with its
    // diagonal bug), sprite-0 hit and all CPU-visible timing stay exactly
    // as with the hardware's 8-per-line limit. Default: hardware (on).
    // Pending dots are drawn first, with the limit they were run under.
    void setSpriteLimit(bool hardware) { sync(); _spriteLimit = hardware; }
    bool spriteLimit() const { return _spriteLimit; }
    // Graphics analysis hook (not state; nullptr detaches). The caller keeps
    // the observer alive while attached.
    void setObserver(PpuObserver *observer) {
        sync();
        _observer = observer;
        _captureBackground = observer && observer->wantsBackground();
    }
    PpuObserver *observer() const { return _observer; }
    // Sprites the current scanline is drawing (evaluated on the line before).
    std::span<const LineSprite> lineSprites() const { syncView(); return {_lineSprites.data(), _lineSpriteCount}; }
    // Dot (scanline * 341 + dot) of this frame's sprite-0 hit, if any.
    std::optional<uint32_t> spriteZeroHitDot() const { syncView(); return _spriteZeroHitDot; }

private:
    // Catching up is invisible to the emulated program, so const views may do it.
    void syncView() const { const_cast<NesPpu *>(this)->sync(); }
    void catchUp();
    void stepDot();
    void renderVisibleSpan();
    template <bool Capture> void renderVisibleSpanAs();
    void renderLineTail();
    struct SpriteDot {
        uint8_t value = 0; // 0: transparent.
        uint8_t palette = 0;
        bool behind = false;
        bool zero = false;
    };
    void buildSpriteRow();
    template <bool Capture> void spanPixel(int x);
    std::array<SpriteDot, ScreenFrames::width> _spriteRow{};
    bool _spriteRowUsed = false;
    void useCartridge(Cartridge &cartridge);
    void refreshWindows();
    // PI3: CHR blocks and nametable offsets cached from the cartridge while
    // its mapGeneration() stays the same (null: no cache, ask the mapper).
    const uint32_t *_mapGeneration = nullptr;
    bool _watchAddress = false; // The mapper wants every PPU bus address.
    bool _mapperNametables = false; // The mapper may supply nametables (MMC5).
    void fetchSpritePattern(unsigned slot);
    uint32_t _windowGeneration = 0;
    std::array<const uint8_t *, 8> _chrWindows{};
    std::array<uint16_t, 4> _nametableOffsets{};
    void transferLineSprites();
    uint32_t _pendingDots = 0;
    uint8_t readVram(uint16_t address, bool report = true);
    void writeVram(uint16_t address, uint8_t value);
    uint16_t ciramOffset(uint16_t address) const;
    uint8_t readPalette(uint16_t address) const;
    uint8_t statusRead() const { return static_cast<uint8_t>((_status & 0xe0u) | (latch() & 0x1fu)); }
    uint8_t latch() const;
    void refreshLatch(uint8_t value, uint8_t bits);
    uint8_t dataRead() const;
    void incrementAfterData();
    bool renderingLine() const { return _scanline < visibleLines || _scanline == _lines - 1; }

    void renderDot();
    void evaluateSprites();
    void fetchSprite(unsigned slot);
    bool oamRefreshLine() const;
    void fetchBackground();
    void loadShifters();
    void outputPixel();
    void captureBackgroundPixel(int x);
    void startVblank();
    void advance();

    Cartridge *_cartridge = nullptr;
    PpuScroll _scroll;
    uint8_t _control = 0;
    uint8_t _mask = 0;
    uint8_t _status = 0;
    uint8_t _oamAddress = 0;
    uint8_t _readBuffer = 0;
    // PPU-side data bus latch ("decay register"). Each bit keeps its value
    // for latchDecayFrames() after it was last driven, then reads as 0.
    uint8_t _ioLatch = 0;
    std::array<uint64_t, 8> _latchStamp{}; // Frame number each bit was last driven.
    std::array<uint8_t, 256> _oam{};
    std::array<uint8_t, 32> _palette{};
    std::array<uint8_t, 2048> _ciram{};

    // Raster. Power-on starts at the pre-render line so the first frame is whole.
    int _lines = 262;
    bool _oddFrameSkip = true;
    int _scanline = 261;
    int _dot = 0;
    bool _oddFrame = false;

    // Background pipeline.
    uint8_t _nextTile = 0;
    uint8_t _nextAttribute = 0;
    uint8_t _nextLow = 0;
    uint8_t _nextHigh = 0;
    uint16_t _patternLow = 0;
    uint16_t _patternHigh = 0;
    uint16_t _attributeLow = 0;
    uint16_t _attributeHigh = 0;

    // Sprite pipeline: evaluated during line N for N+1, fetched on dots 257-320.
    struct Pending {
        uint8_t y, tile, attributes, x;
        bool zero;
    };
    std::array<Pending, 8> _pending{};
    std::array<uint8_t, 8> _pendingIndex{}; // OAM entry per slot (observer only, not state).
    PpuObserver *_observer = nullptr;
    bool _captureBackground = false;
    std::array<uint8_t, 256> _backgroundLine{};
    uint16_t _lineStartV = 0;
    void reportSprite(uint8_t index, uint8_t y, uint8_t tile, uint8_t attributes, uint8_t x, unsigned row,
                      uint8_t low, uint8_t high) const;
    std::size_t _pendingCount = 0;
    std::array<LineSprite, 8> _nextSprites{};
    std::array<LineSprite, 8> _lineSprites{};
    std::size_t _lineSpriteCount = 0;
    std::optional<uint32_t> _spriteZeroHitDot;
    bool _pal = false;
    bool _spriteLimit = true;
    // Sprites beyond the eighth on a line, drawn only when the limit is off.
    // Their patterns come from side-effect-free peeks: the mapper never sees
    // fetches the hardware would not make.
    std::array<Pending, 56> _extraPending{};
    std::array<uint8_t, 56> _extraIndex{}; // Observer only, not state.
    std::size_t _extraPendingCount = 0;
    std::array<LineSprite, 56> _extraLine{};
    std::size_t _extraLineCount = 0;
    bool _skipDot = false;
    unsigned _vblankAge = 0;       // Dots processed since the flag was set.
    bool _suppressVblank = false;  // $2002 read one dot before the flag would set.
    // A $2007 read right after another (e.g. the dummy read of LDA $20F7,X)
    // returns the previous read's value: the read buffer has not been
    // refilled yet. Refill and increment still happen (double_2007_read).
    uint8_t _dataReadCooldown = 0; // PPU dots until a new $2007 read sees the buffer.
    uint8_t _lastDataValue = 0;

    IndexFrame _working{};
    IndexFrame _completed{};
    ScreenFrames _frames;
};
} // namespace matnes
