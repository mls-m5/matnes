#pragma once

#include "cartridge.h"
#include <cstdint>

namespace matnes {
// Clock/interrupt seams only. CPU register ownership and actual PPU/APU
// hardware are later tasks; the legacy graphics/audio prototypes are not used.
class IPpuClock {
public:
    virtual ~IPpuClock() = default;
    virtual void clockDot(Cartridge &cartridge) = 0;
    virtual bool nmiAsserted() const = 0;
    virtual uint64_t frameNumber() const = 0;
};
class IApuClock {
public:
    virtual ~IApuClock() = default;
    virtual void clockCpu() = 0;
    virtual bool irqPending() const = 0;
};

// Deliberate counting test doubles, NOT an emulated raster or audio generator.
class PpuClockCounter final : public IPpuClock {
public:
    void clockDot(Cartridge &) override { ++_dots; }
    bool nmiAsserted() const override { return false; }
    uint64_t frameNumber() const override { return 0; }
    uint64_t dots() const { return _dots; }
private:
    uint64_t _dots = 0;
};
class ApuClockCounter final : public IApuClock {
public:
    void clockCpu() override { ++_cycles; }
    bool irqPending() const override { return false; }
    uint64_t cycles() const { return _cycles; }
private:
    uint64_t _cycles = 0;
};
} // namespace matnes
