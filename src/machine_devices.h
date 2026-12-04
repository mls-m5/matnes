#pragma once

#include "cartridge.h"
#include "state_io.h"
#include "timing_profile.h"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace matnes {
// Clock, interrupt and CPU register seams. Actual PPU/APU/controller hardware
// are later tasks; the legacy graphics/audio prototypes are not used.
class IPpu {
public:
    virtual ~IPpu() = default;
    // Called once by Machine; register accesses to PPU memory go through it.
    virtual void attachCartridge(Cartridge &) {}
    // Called once by Machine with the machine's region clock (scanlines etc.).
    virtual void setTiming(const TimingProfile &) {}
    virtual void clockDot(Cartridge &cartridge) = 0;
    virtual bool nmiAsserted() const = 0;
    // Runs `count` (<= 8) dots; bit i of the result is nmiAsserted() after
    // dot i, so the CPU's edge latch still sees every dot. One virtual call
    // per CPU cycle instead of two per dot; NesPpu overrides it.
    // Brings deferred work up to date before anything outside the PPU can
    // observe or change it (PI3 catch-up); a no-op for per-dot PPUs.
    virtual void sync() {}
    virtual unsigned clockDots(Cartridge &cartridge, unsigned count) {
        unsigned levels = 0;
        for (unsigned dot = 0; dot < count; ++dot) {
            clockDot(cartridge);
            if (nmiAsserted()) levels |= 1u << dot;
        }
        return levels;
    }
    virtual uint64_t frameNumber() const = 0;
    // CPU $2000..3FFF, already reduced to register 0..7. A read returns the
    // PPU's full data byte (the PPU drives all eight lines from its own latch).
    virtual void writeRegister(uint8_t index, uint8_t value) = 0;
    virtual uint8_t readRegister(uint8_t index) = 0;
    // Debugger view of a register, without clearing flags or moving addresses.
    virtual std::optional<uint8_t> peekRegister(uint8_t index) const = 0;
    virtual void saveState(StateWriter &) const { throw StateError("this PPU does not support savestates"); }
    virtual void loadState(StateReader &) { throw StateError("this PPU does not support savestates"); }
};
class IApu {
public:
    virtual ~IApu() = default;
    virtual void clockCpu() = 0;
    virtual bool irqPending() const = 0;
    // CPU writes to $4000..4013, $4015 and $4017 (address unchanged).
    virtual void writeRegister(uint16_t address, uint8_t value) = 0;
    // $4015 read. Bit 5 is not driven by the APU; the bus supplies open bus.
    virtual uint8_t readStatus() = 0;
    virtual uint8_t peekStatus() const = 0;
    // The console's reset button (not power-on): see Apu2A03::reset().
    virtual void reset() {}
    // ST1 savestates; test doubles keep the refusing default.
    virtual void saveState(StateWriter &) const { throw StateError("this APU does not support savestates"); }
    virtual void loadState(StateReader &) { throw StateError("this APU does not support savestates"); }
    // E2 DMC sample DMA: address wanted now, and the byte the DMA fetched.
    virtual std::optional<uint16_t> dmcDmaRequest() const { return std::nullopt; }
    // Optional fast path: a flag, valid after each clockCpu(), that is true
    // exactly when dmcDmaRequest() has a value; lets the machine skip a
    // virtual call per cycle. nullptr: always ask dmcDmaRequest().
    virtual const bool *dmcDmaRequestFlag() const { return nullptr; }
    virtual void dmcDmaComplete(uint8_t) {}
};
// Standard pad button mask, in the order the pad shifts them out.
namespace button {
inline constexpr uint8_t a = 0x01, b = 0x02, select = 0x04, start = 0x08;
inline constexpr uint8_t up = 0x10, down = 0x20, left = 0x40, right = 0x80;
} // namespace button

// The two controller ports. Only D0..D4 are driven; D5..D7 stay open bus.
class IControllerPorts {
public:
    virtual ~IControllerPorts() = default;
    virtual void writeStrobe(uint8_t value) = 0; // CPU write to $4016.
    virtual uint8_t read(unsigned port) = 0;     // port 0 = $4016, 1 = $4017.
    virtual uint8_t peek(unsigned port) const = 0;
    // Frontends only set the held buttons (button::* mask) per port.
    virtual void setButtons(unsigned port, uint8_t mask) = 0;
    virtual void saveState(StateWriter &) const { throw StateError("these controllers do not support savestates"); }
    virtual void loadState(StateReader &) { throw StateError("these controllers do not support savestates"); }
};

// Two standard NES pads (4021 shift registers). While strobe is high the
// register reloads continuously, so reads return A; high->low latches the
// buttons. Each read shifts out A,B,Select,Start,Up,Down,Left,Right, then 1s.
class StandardControllers final : public IControllerPorts {
public:
    void writeStrobe(uint8_t value) override {
        _strobe = (value & 1u) != 0;
        if (_strobe) reload();
    }
    uint8_t read(unsigned port) override {
        port &= 1u;
        if (_strobe) return static_cast<uint8_t>(_held[port] & 1u);
        const auto bit = static_cast<uint8_t>(_shift[port] & 1u);
        _shift[port] = static_cast<uint16_t>((_shift[port] >> 1) | 0x8000u); // Fill with 1s.
        return bit;
    }
    uint8_t peek(unsigned port) const override {
        port &= 1u;
        return static_cast<uint8_t>((_strobe ? _held[port] : _shift[port]) & 1u);
    }
    void setButtons(unsigned port, uint8_t mask) override {
        _held[port & 1u] = mask;
        if (_strobe) reload();
    }
    uint8_t held(unsigned port) const { return _held[port & 1u]; }
    void saveState(StateWriter &out) const override {
        out.boolean(_strobe);
        for (unsigned p = 0; p < 2; ++p) {
            out.u8(_held[p]);
            out.u16(_shift[p]);
        }
    }
    void loadState(StateReader &in) override {
        const bool strobe = in.boolean();
        std::array<uint8_t, 2> held{};
        std::array<uint16_t, 2> shift{};
        for (unsigned p = 0; p < 2; ++p) {
            held[p] = in.u8();
            shift[p] = in.u16();
        }
        _strobe = strobe;
        _held = held;
        _shift = shift;
    }
private:
    void reload() {
        // Bits beyond the eighth read back as 1 (the serial input is pulled high).
        for (unsigned p = 0; p < 2; ++p) _shift[p] = static_cast<uint16_t>(0xff00u | _held[p]);
    }
    bool _strobe = false;
    std::array<uint8_t, 2> _held{};
    // Power-on: as if latched with no button pressed (eight 0s, then 1s).
    std::array<uint16_t, 2> _shift{0xff00, 0xff00};
};
// Write to $4014. The real transfer and its CPU stall belong to C3.
class IOamDmaPort {
public:
    virtual ~IOamDmaPort() = default;
    virtual void requestOamDma(uint8_t page) = 0;
};

struct PortWrite {
    uint16_t address;
    uint8_t value;
    bool operator==(const PortWrite &) const = default;
};

// Deliberate counting/logging test doubles, NOT an emulated raster, audio
// generator or joypad. They answer register reads with zero.
class PpuClockCounter final : public IPpu {
public:
    void clockDot(Cartridge &) override { ++_dots; }
    bool nmiAsserted() const override { return false; }
    uint64_t frameNumber() const override { return 0; }
    void writeRegister(uint8_t index, uint8_t value) override { writes.push_back({index, value}); }
    uint8_t readRegister(uint8_t index) override { reads.push_back(index); return 0; }
    std::optional<uint8_t> peekRegister(uint8_t) const override { return 0; }
    uint64_t dots() const { return _dots; }
    std::vector<PortWrite> writes; // address = register index 0..7.
    std::vector<uint8_t> reads;
private:
    uint64_t _dots = 0;
};
class ApuClockCounter final : public IApu {
public:
    void clockCpu() override { ++_cycles; }
    bool irqPending() const override { return false; }
    void writeRegister(uint16_t address, uint8_t value) override { writes.push_back({address, value}); }
    uint8_t readStatus() override { ++statusReads; return 0; }
    uint8_t peekStatus() const override { return 0; }
    uint64_t cycles() const { return _cycles; }
    std::vector<PortWrite> writes;
    uint64_t statusReads = 0;
private:
    uint64_t _cycles = 0;
};
class ControllerPortsCounter final : public IControllerPorts {
public:
    void writeStrobe(uint8_t value) override { strobes.push_back(value); }
    uint8_t read(unsigned port) override { reads.push_back(port); return 0; }
    uint8_t peek(unsigned) const override { return 0; }
    void setButtons(unsigned, uint8_t) override {}
    std::vector<uint8_t> strobes;
    std::vector<unsigned> reads;
};
} // namespace matnes
