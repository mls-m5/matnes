#include "audio_output.h"

#include <algorithm>
#include <cmath>

namespace matnes::audio {
const MixTables &mixTables() {
    static const MixTables tables = [] {
        MixTables t;
        for (std::size_t n = 1; n < t.pulse.size(); ++n) t.pulse[n] = static_cast<float>(95.52 / (8128.0 / static_cast<double>(n) + 100.0));
        for (std::size_t n = 1; n < t.tnd.size(); ++n) t.tnd[n] = static_cast<float>(163.67 / (24329.0 / static_cast<double>(n) + 100.0));
        return t;
    }();
    return tables;
}

float mixApu(const Apu2A03 &apu, float expansion) {
    return mix(apu.pulseOutput(0), apu.pulseOutput(1), apu.triangleOutput(), apu.noiseOutput(), apu.dmcOutput()) +
           expansion;
}

void SampleRing::push(float sample) {
    if (_size == _data.size()) {
        _head = (_head + 1) % _data.size(); // Drop the oldest.
        --_size;
        ++_overflows;
    }
    _data[(_head + _size) % _data.size()] = sample;
    ++_size;
}

std::size_t SampleRing::pop(std::span<float> out) {
    const std::size_t real = std::min(out.size(), _size);
    for (std::size_t i = 0; i < real; ++i) {
        out[i] = _data[_head];
        _head = (_head + 1) % _data.size();
    }
    _size -= real;
    if (real > 0) _last = out[real - 1];
    if (real < out.size()) {
        ++_underflows;
        std::fill(out.begin() + static_cast<std::ptrdiff_t>(real), out.end(), _last);
    }
    return real;
}

PcmGenerator::PcmGenerator(double cpuHz, unsigned sampleRate, std::size_t ringCapacity)
    : _cpuHz(cpuHz), _sampleRate(sampleRate), _step(sampleRate), _ring(ringCapacity) {}

void PcmGenerator::onCpuCycle(float level) {
    _sum += level;
    ++_count;
    _phase += _step;
    if (_phase < _cpuHz) return;
    _phase -= _cpuHz;
    const auto average = static_cast<float>(_sum / _count);
    _sum = 0;
    _count = 0;
    // First-order DC blocker (~37 Hz at 48 kHz), then centre and scale.
    const float out = average - _highPassIn + 0.995f * _highPassOut;
    _highPassIn = average;
    _highPassOut = out;
    const float sample = std::clamp(out * 1.25f, -1.0f, 1.0f);
    _peak = std::max(_peak, std::abs(sample));
    _ring.push(sample);
    ++_produced;
}

void PcmGenerator::setBacklog(std::size_t queued, std::size_t target) {
    if (target == 0) return;
    // Proportional control on the queue error, limited to +-0.5 %. The queue
    // level jumps by a picture's worth of samples every call, so the result
    // is low-pass filtered: otherwise that granularity warbles the pitch.
    const double error = (static_cast<double>(target) - static_cast<double>(queued)) / static_cast<double>(target);
    const double wanted = std::clamp(1.0 + 0.005 * error, 0.995, 1.005);
    _adjust += 0.05 * (wanted - _adjust);
    _step = _sampleRate * _adjust / _speed;
}

void PcmGenerator::setSpeed(double speed) {
    _speed = std::clamp(speed, 0.25, 4.0);
    _step = _sampleRate * _adjust / _speed;
}

void PcmGenerator::reset() {
    _ring.clear();
    _phase = 0;
    _sum = 0;
    _count = 0;
    _highPassIn = _highPassOut = 0;
    _adjust = 1.0;
    _step = _sampleRate / _speed;
    _peak = 0;
}
OutputPacer::Step OutputPacer::before(std::size_t reported, double now) {
    Step step;
    const double report = static_cast<double>(reported);
    if (!_anchored) {
        // Start (or after a reset): fill up to the target once.
        anchor(now, report);
        if (reported < _target) {
            step.silence = _target - reported;
            ++_pads;
        }
        step.backlog = std::max(reported, _target);
        _lastBacklog = static_cast<double>(step.backlog);
        return step;
    }
    double backlog = estimate(now);
    // What is unplayed lies between the device's report and the report plus
    // the device buffer; outside that range the two clocks have drifted.
    if (report > backlog) {
        anchor(now, report);
        backlog = report;
    } else if (_deviceBuffer != 0 && backlog > report + static_cast<double>(_deviceBuffer)) {
        backlog = report + static_cast<double>(_deviceBuffer);
        anchor(now, backlog);
    }
    if (backlog <= 0.0) {
        // The device has played more than it was given: it ran dry and
        // played silence. Resync with one fill up to the target.
        ++_underruns;
        ++_pads;
        anchor(now, report);
        step.silence = reported < _target ? _target - reported : 0;
        backlog = static_cast<double>(std::max(reported, _target));
    } else if (backlog > static_cast<double>(capTargets * _target) && reported > _target) {
        // Far too much queued (a stall, then a burst): drop the device queue
        // and keep what the device itself already holds.
        ++_clears;
        step.clear = true;
        backlog -= report;
        anchor(now, backlog);
    }
    // The follower holds the queue (not counting the device buffer) at the
    // target, so a whole target of margin stays in front of the device.
    const double queuedPart = std::max(report, backlog - static_cast<double>(_deviceBuffer));
    step.backlog = static_cast<std::size_t>(queuedPart + 0.5);
    _lastBacklog = backlog;
    return step;
}
} // namespace matnes::audio
