#pragma once

#include "machine_devices.h"

#include <array>
#include <cstdint>
#include <optional>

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

// The NES picture processing unit (2C02 NTSC / 2C07 PAL): memory and CPU
// registers (C1). Raster timing, rendering and sprites follow in C2/C3.
class NesPpu final : public IPpu {
public:
    // IPpu
    void attachCartridge(Cartridge &cartridge) override { _cartridge = &cartridge; }
    void clockDot(Cartridge &cartridge) override;
    bool nmiAsserted() const override { return false; }
    uint64_t frameNumber() const override { return 0; }
    void writeRegister(uint8_t index, uint8_t value) override;
    uint8_t readRegister(uint8_t index) override;
    std::optional<uint8_t> peekRegister(uint8_t index) const override;

    // Side-effect-free views for tests and debugger panels (DBG1/DBG2).
    // PPU address space $0000..3FFF: CHR via mapper, CIRAM via mapper page, palette.
    uint8_t peekVram(uint16_t address) const;
    const PpuScroll &scroll() const { return _scroll; }
    uint8_t control() const { return _control; }
    uint8_t mask() const { return _mask; }
    uint8_t status() const { return _status; }
    uint8_t oamAddress() const { return _oamAddress; }
    const std::array<uint8_t, 256> &oam() const { return _oam; }
    const std::array<uint8_t, 32> &paletteRam() const { return _palette; }
    const std::array<uint8_t, 2048> &ciram() const { return _ciram; }
    uint8_t readBuffer() const { return _readBuffer; }
    uint8_t ioLatch() const { return _ioLatch; }

    // Test/power-on hooks for raster work that is not implemented yet.
    void setStatusForTest(uint8_t status) { _status = status; }

private:
    uint8_t readVram(uint16_t address);
    void writeVram(uint16_t address, uint8_t value);
    uint16_t ciramOffset(uint16_t address) const;
    uint8_t readPalette(uint16_t address) const;
    uint8_t statusRead() const { return static_cast<uint8_t>((_status & 0xe0u) | (_ioLatch & 0x1fu)); }
    uint8_t dataRead() const;
    void incrementAddress();

    Cartridge *_cartridge = nullptr;
    PpuScroll _scroll;
    uint8_t _control = 0;
    uint8_t _mask = 0;
    uint8_t _status = 0;
    uint8_t _oamAddress = 0;
    uint8_t _readBuffer = 0;
    uint8_t _ioLatch = 0; // PPU-side data bus latch; decay is not modelled.
    std::array<uint8_t, 256> _oam{};
    std::array<uint8_t, 32> _palette{};
    std::array<uint8_t, 2048> _ciram{};
};
} // namespace matnes
