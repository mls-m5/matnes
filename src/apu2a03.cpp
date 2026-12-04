#include "apu2a03.h"

namespace matnes {
namespace {
constexpr std::array<uint8_t, 32> lengthTable = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                                 12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
constexpr std::array<std::array<uint8_t, 8>, 4> dutyTable = {{
    {0, 0, 0, 0, 0, 0, 0, 1}, // 12.5 %
    {0, 0, 0, 0, 0, 0, 1, 1}, // 25 %
    {0, 0, 0, 0, 1, 1, 1, 1}, // 50 %
    {1, 1, 1, 1, 1, 1, 0, 0}, // 25 % negated
}};
// Frame sequencer events in CPU cycles after the (delayed) reset, nesdev
// "APU Frame Counter", built from the region's TimingProfile. Index 3..5 of the
// 4-step mode set the frame IRQ flag; index 5 also restarts the sequence. In
// 5-step mode index 3 does nothing and index 4 is the last clock.
std::array<uint32_t, 6> fourStepEvents(const ApuTables &tables) {
    const auto &s = tables.fourStep;
    return {s[0], s[1], s[2], s[3] - 1, s[3], s[3] + 1};
}
std::array<uint32_t, 6> fiveStepEvents(const ApuTables &tables) {
    const auto &s = tables.fourStep;
    return {s[0], s[1], s[2], s[3], tables.fiveStepLast, tables.fiveStepLast + 1};
}
} // namespace

void Apu2A03::Length::load(bool enabled, uint8_t index) {
    if (!enabled) return;
    reload = lengthTable[index & 31u];
    previous = value;
}

// Runs at the end of every CPU cycle: a reload written in the same cycle as a
// half-frame clock of a non-zero counter is ignored, and a halt change only
// affects later clocks (blargg len_reload_timing / len_halt_timing).
void Apu2A03::Length::apply() {
    if (reload != 0) {
        if (value == previous) value = reload;
        reload = 0;
    }
    halt = newHalt;
}

void Apu2A03::Envelope::clock() {
    if (start) {
        start = false;
        decay = 15;
        divider = volume;
    } else if (divider == 0) {
        divider = volume;
        if (decay > 0) --decay;
        else if (loop) decay = 15;
    } else {
        --divider;
    }
}

uint16_t Apu2A03::Pulse::sweepTarget() const {
    const int change = period >> sweepShift;
    if (!sweepNegate) return static_cast<uint16_t>(period + change);
    // Pulse 1 adds the ones' complement, pulse 2 the two's complement.
    const int target = period - change - (second ? 0 : 1);
    return static_cast<uint16_t>(target < 0 ? 0 : target);
}

void Apu2A03::Pulse::clockTimer() {
    if (timer == 0) {
        timer = period;
        step = static_cast<uint8_t>((step - 1) & 7u);
    } else {
        --timer;
    }
}

void Apu2A03::Pulse::clockSweep() {
    if (sweepDivider == 0 && sweepEnabled && sweepShift > 0 && !silenced) {
        period = sweepTarget();
        refreshMute();
    }
    if (sweepDivider == 0 || sweepReload) {
        sweepDivider = sweepPeriod;
        sweepReload = false;
    } else {
        --sweepDivider;
    }
}

uint8_t Apu2A03::Pulse::output() const {
    if (length.value == 0 || silenced || dutyTable[duty][step] == 0) return 0;
    return envelope.output();
}

void Apu2A03::Triangle::clockTimer() {
    if (timer == 0) {
        timer = period;
        if (linear > 0 && length.value > 0) step = static_cast<uint8_t>((step + 1) & 31u);
    } else {
        --timer;
    }
}

void Apu2A03::Triangle::clockLinear() {
    if (linearReload) linear = linearPeriod;
    else if (linear > 0) --linear;
    if (!control) linearReload = false;
}

uint8_t Apu2A03::Triangle::output() const { return static_cast<uint8_t>(step < 16 ? 15 - step : step - 16); }

void Apu2A03::Noise::clockTimer() {
    if (timer == 0) {
        timer = static_cast<uint16_t>(period - 1);
        const auto feedback = (shift ^ (shift >> (shortMode ? 6 : 1))) & 1u;
        shift = static_cast<uint16_t>((shift >> 1) | (feedback << 14));
    } else {
        --timer;
    }
}

uint8_t Apu2A03::Noise::output() const {
    if (length.value == 0 || (shift & 1u) != 0) return 0;
    return envelope.output();
}

void Apu2A03::Dmc::clockTimer() {
    if (timer != 0) {
        --timer;
        return;
    }
    timer = static_cast<uint16_t>(rate / 2 - 1); // Rate is in CPU cycles; the timer counts APU cycles.
    ++outputClocks;
    if (!silence) {
        if ((shift & 1u) != 0) {
            if (level <= 125) level = static_cast<uint8_t>(level + 2);
        } else if (level >= 2) {
            level = static_cast<uint8_t>(level - 2);
        }
    }
    shift >>= 1;
    if (--bitsRemaining == 0) {
        bitsRemaining = 8; // New output cycle: take the buffered byte, if any.
        silence = !bufferFull;
        if (bufferFull) {
            shift = buffer;
            bufferFull = false;
        }
    }
}

std::optional<uint16_t> Apu2A03::dmcDmaRequest() const {
    if (_dmc.bufferFull || _dmc.bytesRemaining == 0 || _dmc.startDelay != 0) return std::nullopt;
    return _dmc.address;
}

void Apu2A03::dmcDmaComplete(uint8_t value) {
    if (_dmc.bufferFull || _dmc.bytesRemaining == 0) return; // Request withdrawn meanwhile.
    _dmc.buffer = value;
    _dmc.bufferFull = true;
    _dmc.address = _dmc.address == 0xffff ? 0x8000 : static_cast<uint16_t>(_dmc.address + 1u);
    if (--_dmc.bytesRemaining == 0) {
        if (_dmc.loop) _dmc.restart();
        else if (_dmc.irqEnabled) _dmcIrq = true;
    }
}

Apu2A03::Apu2A03(Region region)
    : _region(region), _tables(timingFor(region).apuTables), _fourStep(fourStepEvents(_tables)),
      _fiveStep(fiveStepEvents(_tables)) {
    _pulse[1].second = true;
    _noise.period = static_cast<uint16_t>(_tables.noisePeriods[0] / 2);
    _dmc.rate = _tables.dmcRates[0];
    _dmc.timer = static_cast<uint16_t>(_dmc.rate / 2 - 1);
    refreshFrameEvent();
}

uint16_t Apu2A03::noisePeriod(Region region, unsigned index) {
    return timingFor(region).apuTables.noisePeriods[index & 15u];
}
uint16_t Apu2A03::dmcRatePeriod(Region region, unsigned index) {
    return timingFor(region).apuTables.dmcRates[index & 15u];
}

uint8_t Apu2A03::pulseOutput(unsigned channel) const { return _pulse[channel & 1u].output(); }
uint8_t Apu2A03::triangleOutput() const { return _triangle.output(); }
uint8_t Apu2A03::noiseOutput() const { return _noise.output(); }

void Apu2A03::writeRegister(uint16_t address, uint8_t value) {
    ++_outputVersion;
    switch (address) {
    case 0x4000: case 0x4004: {
        auto &pulse = _pulse[(address >> 2) & 1u];
        pulse.duty = static_cast<uint8_t>(value >> 6);
        pulse.envelope.loop = (value & 0x20u) != 0;
        pulse.length.newHalt = pulse.envelope.loop;
        pulse.envelope.constant = (value & 0x10u) != 0;
        pulse.envelope.volume = static_cast<uint8_t>(value & 0x0fu);
        break;
    }
    case 0x4001: case 0x4005: {
        auto &pulse = _pulse[(address >> 2) & 1u];
        pulse.sweepEnabled = (value & 0x80u) != 0;
        pulse.sweepPeriod = static_cast<uint8_t>((value >> 4) & 7u);
        pulse.sweepNegate = (value & 0x08u) != 0;
        pulse.sweepShift = static_cast<uint8_t>(value & 7u);
        pulse.sweepReload = true;
        pulse.refreshMute();
        break;
    }
    case 0x4002: case 0x4006: {
        auto &pulse = _pulse[(address >> 2) & 1u];
        pulse.period = static_cast<uint16_t>((pulse.period & 0x700u) | value);
        pulse.refreshMute();
        break;
    }
    case 0x4003: case 0x4007: {
        auto &pulse = _pulse[(address >> 2) & 1u];
        pulse.period = static_cast<uint16_t>((pulse.period & 0x0ffu) | ((value & 7u) << 8));
        pulse.refreshMute();
        pulse.length.load(pulse.enabled, static_cast<uint8_t>(value >> 3));
        pulse.step = 0;
        pulse.envelope.start = true;
        break;
    }
    case 0x4008:
        _triangle.control = (value & 0x80u) != 0;
        _triangle.length.newHalt = _triangle.control;
        _triangle.linearPeriod = static_cast<uint8_t>(value & 0x7fu);
        break;
    case 0x400a:
        _triangle.period = static_cast<uint16_t>((_triangle.period & 0x700u) | value);
        break;
    case 0x400b:
        _triangle.period = static_cast<uint16_t>((_triangle.period & 0x0ffu) | ((value & 7u) << 8));
        _triangle.length.load(_triangle.enabled, static_cast<uint8_t>(value >> 3));
        _triangle.linearReload = true;
        break;
    case 0x400c:
        _noise.envelope.loop = (value & 0x20u) != 0;
        _noise.length.newHalt = _noise.envelope.loop;
        _noise.envelope.constant = (value & 0x10u) != 0;
        _noise.envelope.volume = static_cast<uint8_t>(value & 0x0fu);
        break;
    case 0x400e:
        _noise.shortMode = (value & 0x80u) != 0;
        _noise.period = static_cast<uint16_t>(_tables.noisePeriods[value & 0x0fu] / 2);
        break;
    case 0x400f:
        _noise.length.load(_noise.enabled, static_cast<uint8_t>(value >> 3));
        _noise.envelope.start = true;
        break;
    case 0x4010:
        _dmc.irqEnabled = (value & 0x80u) != 0;
        if (!_dmc.irqEnabled) _dmcIrq = false;
        _dmc.loop = (value & 0x40u) != 0;
        _dmc.rate = _tables.dmcRates[value & 0x0fu];
        break;
    case 0x4011:
        _dmc.level = static_cast<uint8_t>(value & 0x7fu);
        break;
    case 0x4012:
        _dmc.sampleAddress = value;
        break;
    case 0x4013:
        _dmc.sampleLength = value;
        break;
    case 0x4015: {
        const bool enables[4] = {(value & 1u) != 0, (value & 2u) != 0, (value & 4u) != 0, (value & 8u) != 0};
        Length *lengths[4] = {&_pulse[0].length, &_pulse[1].length, &_triangle.length, &_noise.length};
        _pulse[0].enabled = enables[0];
        _pulse[1].enabled = enables[1];
        _triangle.enabled = enables[2];
        _noise.enabled = enables[3];
        for (unsigned i = 0; i < 4; ++i) {
            if (!enables[i]) {
                lengths[i]->value = 0;
                lengths[i]->reload = 0;
            }
        }
        if ((value & 0x10u) == 0) _dmc.bytesRemaining = 0;
        else if (_dmc.bytesRemaining == 0) {
            _dmc.restart();
            // The first ("load") fetch after an enable waits 3 cycles after a
            // write on an odd cycle and 2 after an even one (nesdev DMA, as
            // Mesen's transfer start delay); blargg sprdma_and_dmc_dma.
            if (!_dmc.bufferFull) _dmc.startDelay = static_cast<uint8_t>((_cycle & 1u) != 0 ? 3 : 2);
        }
        _dmcIrq = false;
        break;
    }
    case 0x4017:
        writeFrameCounter(value);
        break;
    default:
        break; // $4009 and $400D are unused.
    }
}

void Apu2A03::reset() {
    writeRegister(0x4015, 0x00);
    _frameIrq = false;
    writeFrameCounter(_pendingFrameValue); // Holds the last value written.
}

void Apu2A03::writeFrameCounter(uint8_t value) {
    _irqInhibit = (value & 0x40u) != 0;
    if (_irqInhibit) _frameIrq = false;
    _pendingFrameValue = value;
    // The sequencer restarts 3 CPU cycles after a write on an APU cycle
    // (odd index) and 4 after one between APU cycles, counting this cycle's
    // own clockCpu() as the first (calibrated with blargg apu_test 4-6).
    _frameWriteDelay = static_cast<uint8_t>((_cycle & 1u) != 0 ? 3 : 4);
}

uint8_t Apu2A03::peekStatus() const {
    uint8_t status = 0;
    if (_pulse[0].length.value > 0) status |= 0x01;
    if (_pulse[1].length.value > 0) status |= 0x02;
    if (_triangle.length.value > 0) status |= 0x04;
    if (_noise.length.value > 0) status |= 0x08;
    if (_dmc.bytesRemaining > 0) status |= 0x10;
    if (_frameIrq) status |= 0x40;
    if (_dmcIrq) status |= 0x80;
    return status;
}

uint8_t Apu2A03::readStatus() {
    const auto status = peekStatus();
    _frameIrq = false; // Reading acknowledges the frame IRQ only, never the DMC IRQ.
    return status;
}

void Apu2A03::quarterFrame() {
    _pulse[0].envelope.clock();
    _pulse[1].envelope.clock();
    _noise.envelope.clock();
    _triangle.clockLinear();
}

void Apu2A03::halfFrame() {
    _pulse[0].length.clock();
    _pulse[1].length.clock();
    _triangle.length.clock();
    _noise.length.clock();
    _pulse[0].clockSweep();
    _pulse[1].clockSweep();
}

void Apu2A03::refreshFrameEvent() {
    const auto &steps = _fiveStepMode ? _fiveStep : _fourStep;
    _nextFrameEvent = steps[5];
    for (const auto step : steps) {
        if (step > _frameCycle) {
            _nextFrameEvent = step;
            break;
        }
    }
}

void Apu2A03::clockFrameCounter() {
    if (_frameWriteDelay != 0 && --_frameWriteDelay == 0) {
        _fiveStepMode = (_pendingFrameValue & 0x80u) != 0;
        _frameCycle = 0;
        refreshFrameEvent();
        ++_outputVersion;
        if (_fiveStepMode) {
            quarterFrame();
            halfFrame();
        }
        return;
    }
    if (++_frameCycle < _nextFrameEvent) return; // Common case: no step this cycle.
    ++_outputVersion;
    const auto &steps = _fiveStepMode ? _fiveStep : _fourStep;
    const auto setIrq = [this] {
        if (!_fiveStepMode && !_irqInhibit) _frameIrq = true;
    };
    if (_frameCycle == steps[0] || _frameCycle == steps[2]) {
        quarterFrame();
    } else if (_frameCycle == steps[1]) {
        quarterFrame();
        halfFrame();
    } else if (_frameCycle == steps[3]) {
        setIrq();
    } else if (_frameCycle == steps[4]) {
        quarterFrame();
        halfFrame();
        setIrq();
    } else if (_frameCycle == steps[5]) {
        setIrq();
        _frameCycle = 0;
    }
    refreshFrameEvent();
}

void Apu2A03::clockCpu() {
    if (_dmc.startDelay != 0) --_dmc.startDelay;
    clockFrameCounter();
    // A timer at zero reloads and steps its sequencer; a pending length
    // reload may change a length counter.
    if (_triangle.timer == 0 && _triangle.linear > 0 && _triangle.length.value > 0) ++_outputVersion;
    _triangle.clockTimer();
    if ((_cycle & 1u) != 0) {
        if ((_pulse[0].timer == 0) | (_pulse[1].timer == 0) | (_noise.timer == 0)) ++_outputVersion;
        _pulse[0].clockTimer();
        _pulse[1].clockTimer();
        _noise.clockTimer();
    } else {
        // The DMC timer also counts APU cycles, but its reader requests DMA
        // on the other half, so a sample fetch stalls the CPU 4 cycles
        // (halt, dummy, alignment, get): blargg sync_dmc relies on this.
        if (_dmc.timer == 0) ++_outputVersion;
        _dmc.clockTimer();
    }
    if ((_pulse[0].length.reload | _pulse[1].length.reload | _triangle.length.reload | _noise.length.reload) != 0)
        ++_outputVersion;
    _pulse[0].length.apply();
    _pulse[1].length.apply();
    _triangle.length.apply();
    _noise.length.apply();
    _dmcRequest = !_dmc.bufferFull && _dmc.bytesRemaining != 0 && _dmc.startDelay == 0;
    ++_cycle;
}
namespace {
template <typename Length> void saveLength(StateWriter &out, const Length &length) {
    out.u8(length.value);
    out.boolean(length.halt);
    out.boolean(length.newHalt);
    out.u8(length.reload);
    out.u8(length.previous);
}
template <typename Length> void loadLength(StateReader &in, Length &length) {
    length.value = in.u8();
    length.halt = in.boolean();
    length.newHalt = in.boolean();
    length.reload = in.u8();
    length.previous = in.u8();
}
template <typename Envelope> void saveEnvelope(StateWriter &out, const Envelope &envelope) {
    out.boolean(envelope.start);
    out.boolean(envelope.loop);
    out.boolean(envelope.constant);
    out.u8(envelope.volume);
    out.u8(envelope.divider);
    out.u8(envelope.decay);
}
template <typename Envelope> void loadEnvelope(StateReader &in, Envelope &envelope) {
    envelope.start = in.boolean();
    envelope.loop = in.boolean();
    envelope.constant = in.boolean();
    envelope.volume = StateReader::bounded<uint8_t>(in.u8(), 15, "envelope volume");
    envelope.divider = StateReader::bounded<uint8_t>(in.u8(), 15, "envelope divider");
    envelope.decay = StateReader::bounded<uint8_t>(in.u8(), 15, "envelope decay");
}
} // namespace

void Apu2A03::saveState(StateWriter &out) const {
    out.u8(static_cast<uint8_t>(_region));
    out.u64(_cycle);
    for (const auto &pulse : _pulse) {
        out.boolean(pulse.enabled);
        out.u8(pulse.duty);
        out.u8(pulse.step);
        out.u16(pulse.period);
        out.u16(pulse.timer);
        saveEnvelope(out, pulse.envelope);
        saveLength(out, pulse.length);
        out.boolean(pulse.sweepEnabled);
        out.boolean(pulse.sweepNegate);
        out.boolean(pulse.sweepReload);
        out.u8(pulse.sweepPeriod);
        out.u8(pulse.sweepShift);
        out.u8(pulse.sweepDivider);
    }
    out.boolean(_triangle.enabled);
    out.boolean(_triangle.control);
    out.boolean(_triangle.linearReload);
    out.u8(_triangle.linearPeriod);
    out.u8(_triangle.linear);
    out.u16(_triangle.period);
    out.u16(_triangle.timer);
    out.u8(_triangle.step);
    saveLength(out, _triangle.length);
    out.boolean(_noise.enabled);
    out.boolean(_noise.shortMode);
    out.u16(_noise.period);
    out.u16(_noise.timer);
    out.u16(_noise.shift);
    saveEnvelope(out, _noise.envelope);
    saveLength(out, _noise.length);
    out.boolean(_dmc.irqEnabled);
    out.boolean(_dmc.loop);
    out.u16(_dmc.rate);
    out.u16(_dmc.timer);
    out.u8(_dmc.level);
    out.u8(_dmc.sampleAddress);
    out.u8(_dmc.sampleLength);
    out.u8(_dmc.shift);
    out.u8(_dmc.bitsRemaining);
    out.boolean(_dmc.silence);
    out.u16(_dmc.bytesRemaining);
    out.u64(_dmc.outputClocks);
    out.u16(_dmc.address);
    out.boolean(_dmc.bufferFull);
    out.u8(_dmc.buffer);
    out.u8(_dmc.startDelay);
    out.boolean(_fiveStepMode);
    out.boolean(_irqInhibit);
    out.boolean(_frameIrq);
    out.boolean(_dmcIrq);
    out.u32(_frameCycle);
    out.u8(_pendingFrameValue);
    out.u8(_frameWriteDelay);
}

void Apu2A03::loadState(StateReader &in) {
    if (in.u8() != static_cast<uint8_t>(_region)) throw StateError("savestate APU region differs");
    Apu2A03 next(_region); // Fill a copy; commit only when everything parsed.
    next._cycle = in.u64();
    for (auto &pulse : next._pulse) {
        pulse.enabled = in.boolean();
        pulse.duty = StateReader::bounded<uint8_t>(in.u8(), 3, "pulse duty");
        pulse.step = StateReader::bounded<uint8_t>(in.u8(), 7, "pulse step");
        pulse.period = StateReader::bounded<uint16_t>(in.u16(), 0x7ff, "pulse period");
        pulse.timer = StateReader::bounded<uint16_t>(in.u16(), 0x7ff, "pulse timer");
        loadEnvelope(in, pulse.envelope);
        loadLength(in, pulse.length);
        pulse.sweepEnabled = in.boolean();
        pulse.sweepNegate = in.boolean();
        pulse.sweepReload = in.boolean();
        pulse.sweepPeriod = StateReader::bounded<uint8_t>(in.u8(), 7, "sweep period");
        pulse.sweepShift = StateReader::bounded<uint8_t>(in.u8(), 7, "sweep shift");
        pulse.sweepDivider = StateReader::bounded<uint8_t>(in.u8(), 7, "sweep divider");
    }
    next._triangle.enabled = in.boolean();
    next._triangle.control = in.boolean();
    next._triangle.linearReload = in.boolean();
    next._triangle.linearPeriod = StateReader::bounded<uint8_t>(in.u8(), 0x7f, "linear period");
    next._triangle.linear = StateReader::bounded<uint8_t>(in.u8(), 0x7f, "linear counter");
    next._triangle.period = StateReader::bounded<uint16_t>(in.u16(), 0x7ff, "triangle period");
    next._triangle.timer = StateReader::bounded<uint16_t>(in.u16(), 0x7ff, "triangle timer");
    next._triangle.step = StateReader::bounded<uint8_t>(in.u8(), 31, "triangle step");
    loadLength(in, next._triangle.length);
    next._noise.enabled = in.boolean();
    next._noise.shortMode = in.boolean();
    next._noise.period = StateReader::bounded<uint16_t>(in.u16(), 4096, "noise period");
    if (next._noise.period == 0) throw StateError("savestate value out of range: noise period");
    next._noise.timer = StateReader::bounded<uint16_t>(in.u16(), 4096, "noise timer");
    next._noise.shift = StateReader::bounded<uint16_t>(in.u16(), 0x7fff, "noise shift register");
    loadEnvelope(in, next._noise.envelope);
    loadLength(in, next._noise.length);
    next._dmc.irqEnabled = in.boolean();
    next._dmc.loop = in.boolean();
    next._dmc.rate = in.u16();
    if (next._dmc.rate == 0 || next._dmc.rate > 1024) throw StateError("savestate value out of range: DMC rate");
    next._dmc.timer = StateReader::bounded<uint16_t>(in.u16(), 1024, "DMC timer");
    next._dmc.level = StateReader::bounded<uint8_t>(in.u8(), 127, "DMC level");
    next._dmc.sampleAddress = in.u8();
    next._dmc.sampleLength = in.u8();
    next._dmc.shift = in.u8();
    next._dmc.bitsRemaining = StateReader::bounded<uint8_t>(in.u8(), 8, "DMC bits");
    if (next._dmc.bitsRemaining == 0) throw StateError("savestate value out of range: DMC bits");
    next._dmc.silence = in.boolean();
    next._dmc.bytesRemaining = in.u16();
    next._dmc.outputClocks = in.u64();
    next._dmc.address = in.u16();
    next._dmc.bufferFull = in.boolean();
    next._dmc.buffer = in.u8();
    next._dmc.startDelay = StateReader::bounded<uint8_t>(in.u8(), 3, "DMC start delay");
    next._fiveStepMode = in.boolean();
    next._irqInhibit = in.boolean();
    next._frameIrq = in.boolean();
    next._dmcIrq = in.boolean();
    next._frameCycle = StateReader::bounded<uint32_t>(in.u32(), next._fiveStep[5], "frame counter cycle");
    next._pendingFrameValue = in.u8();
    next._frameWriteDelay = StateReader::bounded<uint8_t>(in.u8(), 4, "frame counter delay");
    for (auto &pulse : next._pulse) pulse.refreshMute();
    next.refreshFrameEvent();
    next._dmcRequest = !next._dmc.bufferFull && next._dmc.bytesRemaining != 0 && next._dmc.startDelay == 0;
    ++next._outputVersion;
    *this = next;
}
} // namespace matnes
