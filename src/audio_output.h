#pragma once

#include "apu2a03.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// E4: NES APU mix to PCM, generated from emulated time.
namespace matnes::audio {

// nesdev "APU Mixer" (lookup-table form, the same as the formula):
// pulse_out = 95.52 / (8128 / (p1 + p2) + 100), tnd_out = 163.67 / (24329 / (3t + 2n + d) + 100).
// Results 0..~1; tables are exact for every reachable sum.
struct MixTables {
    std::array<float, 31> pulse{};
    std::array<float, 203> tnd{};
};
const MixTables &mixTables();
inline float mix(unsigned pulse1, unsigned pulse2, unsigned triangle, unsigned noise, unsigned dmc) {
    const MixTables &t = mixTables();
    return t.pulse[pulse1 + pulse2] + t.tnd[3 * triangle + 2 * noise + dmc];
}
// Room for a separately scaled expansion signal (Sunsoft 5B, E3) before the
// final filtering/clipping; FME-7 boards have none, so it stays zero.
float mixApu(const Apu2A03 &apu, float expansion = 0.0f);

// mixApu with the result cached until the APU's outputVersion() changes:
// identical output, but the five channel outputs are only re-read after a
// sequencer step or register write. Reset it (= {}) when the APU changes.
// User gain for expansion audio (Sunsoft 5B) before it is added to the APU
// mix. At 1.0 Gimmick! (Japan)'s 5B voices have about the APU part's RMS
// (an estimate, see docs/audio.md); above about 1.2 its loudest passages
// clip. The owner tunes it by ear.
inline constexpr float defaultExpansionLevel = 1.0f;
inline constexpr float maxExpansionLevel = 2.0f;

class ApuMixer {
public:
    float operator()(const Apu2A03 &apu) {
        if (&apu != _apu || apu.outputVersion() != _version) {
            _apu = &apu;
            _version = apu.outputVersion();
            _level = mixApu(apu);
        }
        return _level;
    }

private:
    const Apu2A03 *_apu = nullptr;
    uint32_t _version = 0;
    float _level = 0.0f;
};

// Preallocated FIFO of mono float samples. Overflow drops the oldest samples,
// underflow pads with the last value; both are counted.
class SampleRing {
public:
    explicit SampleRing(std::size_t capacity = 16384) : _data(capacity) {}
    void push(float sample);
    std::size_t pop(std::span<float> out); // Returns samples that were real (not padding).
    std::size_t size() const { return _size; }
    std::size_t capacity() const { return _data.size(); }
    void clear() { _head = _size = 0; }
    uint64_t overflows() const { return _overflows; }
    uint64_t underflows() const { return _underflows; }
private:
    std::vector<float> _data;
    std::size_t _head = 0; // Oldest sample.
    std::size_t _size = 0;
    float _last = 0.0f;
    uint64_t _overflows = 0;
    uint64_t _underflows = 0;
};

// Turns per-CPU-cycle mixer levels into PCM at `sampleRate`. A fractional
// phase accumulator in integer CPU-cycle units decides when a sample is due;
// each sample is the average of the cycles since the previous one (box filter),
// then a DC-blocking high-pass like the NES output stage.
//
// Resampling after actual speed: the emulated-time-to-output ratio is nudged by
// at most +-0.5 % to keep the frontend's queue near its target, so a 60.10 Hz
// machine locked to a 60.00 Hz display neither underruns nor drifts.
class PcmGenerator {
public:
    PcmGenerator(double cpuHz, unsigned sampleRate, std::size_t ringCapacity = 16384);
    void onCpuCycle(float level);
    SampleRing &ring() { return _ring; }
    const SampleRing &ring() const { return _ring; }
    unsigned sampleRate() const { return _sampleRate; }
    // Frontend reports how many samples are still queued in the device.
    void setBacklog(std::size_t queued, std::size_t target);
    double rateAdjust() const { return _adjust; } // 1.0 = exact emulated time.
    // Emulated seconds per real second (e.g. 1.2 for PAL locked to 60 Hz):
    // fewer samples per emulated second so playback matches real time.
    void setSpeed(double speed);
    double speed() const { return _speed; }
    float peak() const { return _peak; }
    uint64_t samplesProduced() const { return _produced; }
    void reset();
private:
    double _cpuHz;
    unsigned _sampleRate;
    double _adjust = 1.0;
    double _speed = 1.0;
    double _phase = 0.0;  // In "sample units * cpuHz".
    double _step = 0.0;   // sampleRate * adjust per CPU cycle.
    double _sum = 0.0;
    unsigned _count = 0;
    float _highPassIn = 0.0f, _highPassOut = 0.0f;
    float _peak = 0.0f;
    uint64_t _produced = 0;
    SampleRing _ring;
};
// Feeds an audio device whose own queue report may miss samples: SDL2's
// SDL_GetQueuedAudioSize does not see what the driver (an ALSA ring) already
// holds, and under sdl2-compat it counts only SDL3's stream. Trusting that
// report alone made the old frontend pad silence on every picture whenever
// the device drained its queue into a larger hidden buffer: choppy sound and
// latency up to that buffer's size.
//
// The pacer keeps its own estimate of what is still unplayed: samples pushed
// since an anchor minus the time elapsed since then at the device rate. It
//  - pads silence only at start and after a real underrun (the estimate
//    says the device has played more than it was given), never while audio
//    flows;
//  - keeps the estimate between the device's report and the report plus
//    the device buffer (when known), so clock drift cannot accumulate;
//  - clears the device queue once when the backlog exceeds `capTargets`
//    targets (a stall or a burst), then resyncs;
//  - hands the rate follower the queued part: max(report, estimate minus
//    the device buffer), so a whole target stays in front of the device.
class OutputPacer {
public:
    static constexpr unsigned capTargets = 4;
    // rate in samples per second; deviceBuffer: samples the device holds
    // beyond its queue (e.g. 2 x the SDL buffer), 0 if unknown.
    OutputPacer(unsigned rate, std::size_t target, std::size_t deviceBuffer = 0)
        : _rate(rate), _target(target), _deviceBuffer(deviceBuffer) {}
    void setTarget(std::size_t target) { _target = target; }
    std::size_t target() const { return _target; }

    struct Step {
        std::size_t silence = 0; // Queue this much silence first.
        bool clear = false;      // Clear the device queue first.
        std::size_t backlog = 0; // For PcmGenerator::setBacklog (with what is about to be queued).
    };
    // Before queueing a picture's samples: `reported` is the device's queue
    // report in samples, `now` a monotonic time in seconds.
    Step before(std::size_t reported, double now);
    // After queueing `samples` (silence included).
    void queued(std::size_t samples) { _pushed += static_cast<double>(samples); }
    // Pause, unload or an explicit device clear: start over.
    void reset() { _anchored = false; }

    double estimate(double now) const { return _anchored ? _pushed - (now - _anchorTime) * _rate : 0.0; }
    uint64_t pads() const { return _pads; }
    uint64_t underruns() const { return _underruns; }
    uint64_t clears() const { return _clears; }
    double lastBacklog() const { return _lastBacklog; }

private:
    void anchor(double now, double backlog) {
        _anchored = true;
        _anchorTime = now;
        _pushed = backlog;
    }

    unsigned _rate;
    std::size_t _target;
    std::size_t _deviceBuffer;
    bool _anchored = false;
    double _anchorTime = 0.0;
    double _pushed = 0.0; // Since the anchor, including what was unplayed then.
    uint64_t _pads = 0;
    uint64_t _underruns = 0;
    uint64_t _clears = 0;
    double _lastBacklog = 0.0;
};
} // namespace matnes::audio
