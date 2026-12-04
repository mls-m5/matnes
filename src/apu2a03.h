#pragma once

#include "board_profile.h"
#include "machine_devices.h"
#include "timing_profile.h"
#include <array>
#include <cstdint>

namespace matnes {
// 2A03/2A07 APU: two pulse channels, triangle, noise, frame counter and the DMC
// output unit. Registers are decoded explicitly; nothing is indexed by address.
// Every timer is clocked from clockCpu(), never from an audio callback. Region
// selects the frame sequencer, noise and DMC period tables (TimingProfile).
//
// Clock contract (docs/machine-clock.md): within one machine cycle the CPU bus
// access (register write/status read) happens before clockCpu(). Odd cycles
// since power-on (0-based) are "APU cycles": pulse and noise timers tick there.
//
// DMC: registers, rate timer, output shifter and (E2) the memory reader with
// loop and end-of-sample IRQ; the machine performs the DMA and CPU stall.
// Mixing to PCM is E4: channels expose their 4/7-bit output levels here.
class Apu2A03 final : public IApu {
public:
    explicit Apu2A03(Region region = Region::Ntsc);

    void clockCpu() override;
    bool irqPending() const override { return _frameIrq || _dmcIrq; }
    void writeRegister(uint16_t address, uint8_t value) override;
    // Reset button (blargg apu_reset): $4015 is cleared (lengths, DMC, DMC
    // IRQ), the frame IRQ flag is cleared and the last value written to
    // $4017 is written again; the triangle's linear counter is unaffected.
    void reset() override;
    uint8_t readStatus() override;
    uint8_t peekStatus() const override;
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    // E2: the DMC memory reader asks the machine for a DMA while its sample
    // buffer is empty and bytes remain; the machine reads through the CPU bus
    // (current mapping) and hands the byte back.
    std::optional<uint16_t> dmcDmaRequest() const override;
    void dmcDmaComplete(uint8_t value) override;
    const bool *dmcDmaRequestFlag() const override { return &_dmcRequest; }

    // Debug/test views; no side effects.
    Region region() const { return _region; }
    uint64_t cycles() const { return _cycle; }
    bool frameIrqFlag() const { return _frameIrq; }
    bool dmcIrqFlag() const { return _dmcIrq; }
    uint8_t pulseOutput(unsigned channel) const;   // 0..15
    uint8_t triangleOutput() const;                 // 0..15
    uint8_t noiseOutput() const;                    // 0..15
    uint8_t dmcOutput() const { return _dmc.level; } // 0..127
    // Changes whenever a channel output above may have changed (sequencer
    // steps, frame counter events, register writes, loadState), so a mixer
    // can reuse its last result while it stays the same.
    uint32_t outputVersion() const { return _outputVersion; }
    uint8_t pulseLength(unsigned channel) const { return _pulse[channel & 1].length.value; }
    uint8_t triangleLength() const { return _triangle.length.value; }
    uint8_t noiseLength() const { return _noise.length.value; }
    uint16_t pulsePeriod(unsigned channel) const { return _pulse[channel & 1].period; }
    uint8_t pulseSequenceStep(unsigned channel) const { return _pulse[channel & 1].step; }
    uint8_t pulseEnvelope(unsigned channel) const { return _pulse[channel & 1].envelope.decay; }
    uint8_t triangleStep() const { return _triangle.step; }
    uint8_t triangleLinear() const { return _triangle.linear; }
    uint16_t noiseShiftRegister() const { return _noise.shift; }
    uint64_t dmcOutputClocks() const { return _dmc.outputClocks; }
    uint16_t dmcBytesRemaining() const { return _dmc.bytesRemaining; }
    uint16_t dmcAddress() const { return _dmc.address; }
    std::optional<uint8_t> dmcSampleBuffer() const {
        return _dmc.bufferFull ? std::optional<uint8_t>(_dmc.buffer) : std::nullopt;
    }
    uint16_t dmcRate() const { return _dmc.rate; }

    static uint16_t noisePeriod(Region region, unsigned index);
    static uint16_t dmcRatePeriod(Region region, unsigned index);

private:
    struct Length {
        uint8_t value = 0;
        bool halt = false;
        bool newHalt = false;
        uint8_t reload = 0;
        uint8_t previous = 0;
        void clock() { if (!halt && value > 0) --value; }
        void load(bool enabled, uint8_t index);
        void apply();
    };
    struct Envelope {
        bool start = false;
        bool loop = false;
        bool constant = false;
        uint8_t volume = 0;
        uint8_t divider = 0;
        uint8_t decay = 0;
        void clock();
        uint8_t output() const { return constant ? volume : decay; }
    };
    struct Pulse {
        bool second = false; // Pulse 2 negates with two's complement.
        bool enabled = false;
        uint8_t duty = 0;
        uint8_t step = 0;
        uint16_t period = 0;
        uint16_t timer = 0;
        Envelope envelope;
        Length length;
        bool sweepEnabled = false;
        bool sweepNegate = false;
        bool sweepReload = false;
        uint8_t sweepPeriod = 0;
        uint8_t sweepShift = 0;
        uint8_t sweepDivider = 0;
        uint16_t sweepTarget() const;
        bool muted() const { return period < 8 || sweepTarget() > 0x7ff; }
        bool silenced = true; // muted(), refreshed whenever period or sweep changes.
        void refreshMute() { silenced = muted(); }
        void clockTimer();
        void clockSweep();
        uint8_t output() const;
    };
    struct Triangle {
        bool enabled = false;
        bool control = false;
        bool linearReload = false;
        uint8_t linearPeriod = 0;
        uint8_t linear = 0;
        uint16_t period = 0;
        uint16_t timer = 0;
        uint8_t step = 0;
        Length length;
        void clockTimer();
        void clockLinear();
        uint8_t output() const;
    };
    struct Noise {
        bool enabled = false;
        bool shortMode = false;
        uint16_t period = 0; // In APU cycles.
        uint16_t timer = 0;
        uint16_t shift = 1;
        Envelope envelope;
        Length length;
        void clockTimer();
        uint8_t output() const;
    };
    struct Dmc {
        bool irqEnabled = false;
        bool loop = false;
        uint16_t rate = 0; // CPU cycles per output bit.
        uint16_t timer = 0;
        uint8_t level = 0;
        uint8_t sampleAddress = 0;
        uint8_t sampleLength = 0;
        uint8_t shift = 0;
        uint8_t bitsRemaining = 8;
        bool silence = true;
        uint16_t bytesRemaining = 0;
        uint64_t outputClocks = 0;
        uint16_t address = 0;      // Next sample byte ($8000..FFFF).
        bool bufferFull = false;
        uint8_t buffer = 0;
        uint8_t startDelay = 0;    // CPU cycles before a $4015 enable may fetch.
        void clockTimer();
        void restart() {
            address = static_cast<uint16_t>(0xc000u + sampleAddress * 64u);
            bytesRemaining = static_cast<uint16_t>(sampleLength * 16u + 1u);
        }
    };

    void quarterFrame();
    void halfFrame();
    void clockFrameCounter();
    void writeFrameCounter(uint8_t value);

    Region _region;
    ApuTables _tables;
    std::array<uint32_t, 6> _fourStep;
    std::array<uint32_t, 6> _fiveStep;

    uint64_t _cycle = 0;
    std::array<Pulse, 2> _pulse{};
    Triangle _triangle;
    Noise _noise;
    Dmc _dmc;

    bool _fiveStepMode = false;
    bool _irqInhibit = false;
    bool _frameIrq = false;
    bool _dmcIrq = false;
    bool _dmcRequest = false; // dmcDmaRequest().has_value(), refreshed each clockCpu().
    uint32_t _frameCycle = 0;
    uint32_t _outputVersion = 0;
    uint32_t _nextFrameEvent = 0; // Smallest sequencer step above _frameCycle.
    void refreshFrameEvent();
    uint8_t _pendingFrameValue = 0;
    uint8_t _frameWriteDelay = 0; // CPU cycles until a $4017 write takes effect.
};
} // namespace matnes
