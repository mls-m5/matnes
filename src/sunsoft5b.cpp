#include "sunsoft5b.h"

#include <cmath>
#include <sstream>

namespace matnes {
namespace {
// 3 dB per volume step relative to 15; 0 is silent.
std::array<float, 16> makeVolumes() {
    std::array<float, 16> table{};
    for (int v = 1; v < 16; ++v) table[v] = Sunsoft5bAudio::channelScale * std::pow(10.0f, -3.0f * (15 - v) / 20.0f);
    return table;
}
const std::array<float, 16> volumes = makeVolumes();
} // namespace

uint16_t Sunsoft5bAudio::tonePeriod(unsigned channel) const {
    const unsigned c = channel % 3;
    return static_cast<uint16_t>(_regs[2 * c] | ((_regs[2 * c + 1] & 0x0fu) << 8));
}

void Sunsoft5bAudio::writeData(uint8_t value) {
    if ((_select & 0xf0u) != 0) return; // High nibble set: data writes are ignored.
    const unsigned index = _select & 0x0fu;
    _regs[index] = value;
    if (index == 7 && (value & 0x38u) != 0x38u) _usedNoise = true;
    if (index >= 8 && index <= 10 && (value & 0x10u) != 0) _usedEnvelope = true;
    updateOutput();
}

void Sunsoft5bAudio::clockCpu() {
    if (++_divider < 16) return;
    _divider = 0;
    for (unsigned c = 0; c < 3; ++c) {
        const uint16_t period = tonePeriod(c);
        if (++_toneCounter[c] >= (period == 0 ? 1 : period)) {
            _toneCounter[c] = 0;
            _tone[c] = !_tone[c];
        }
    }
    _noiseHalf = !_noiseHalf;
    if (_noiseHalf) {
        const uint8_t period = static_cast<uint8_t>(_regs[6] & 0x1fu);
        if (++_noiseCounter >= (period == 0 ? 1 : period)) {
            _noiseCounter = 0;
            const uint32_t bit = (_lfsr ^ (_lfsr >> 3)) & 1u;
            _lfsr = (_lfsr >> 1) | (bit << 16);
        }
    }
    updateOutput();
}

void Sunsoft5bAudio::updateOutput() {
    const uint8_t mixer = _regs[7];
    const bool noise = (_lfsr & 1u) != 0;
    float sum = 0.0f;
    for (unsigned c = 0; c < 3; ++c) {
        const bool toneOn = (mixer & (1u << c)) == 0;
        const bool noiseOn = (mixer & (8u << c)) == 0;
        const bool high = (!toneOn || _tone[c]) && (!noiseOn || noise);
        const uint8_t volume = _regs[8 + c];
        if (high && (volume & 0x10u) == 0) sum += volumes[volume & 0x0fu];
    }
    _output = sum;
}

void Sunsoft5bAudio::saveState(StateWriter &out) const {
    out.u8(_select);
    out.bytes(_regs);
    out.u8(_divider);
    for (unsigned c = 0; c < 3; ++c) {
        out.u16(_toneCounter[c]);
        out.boolean(_tone[c]);
    }
    out.u8(_noiseCounter);
    out.boolean(_noiseHalf);
    out.u32(_lfsr);
}

void Sunsoft5bAudio::loadState(StateReader &in) {
    Sunsoft5bAudio next = *this;
    next._select = in.u8();
    in.bytes(next._regs);
    next._divider = StateReader::bounded<uint8_t>(in.u8(), 15, "5B divider");
    for (unsigned c = 0; c < 3; ++c) {
        next._toneCounter[c] = StateReader::bounded<uint16_t>(in.u16(), 0x0fff, "5B tone counter");
        next._tone[c] = in.boolean();
    }
    next._noiseCounter = StateReader::bounded<uint8_t>(in.u8(), 0x1f, "5B noise counter");
    next._noiseHalf = in.boolean();
    next._lfsr = StateReader::bounded<uint32_t>(in.u32(), 0x1ffff, "5B noise LFSR");
    if (next._lfsr == 0) throw StateError("savestate value out of range: 5B noise LFSR");
    next.updateOutput();
    *this = next;
}

std::string Sunsoft5bAudio::describe() const {
    std::ostringstream out;
    out << "5B";
    for (unsigned c = 0; c < 3; ++c) {
        out << ' ' << static_cast<char>('A' + c) << " period " << tonePeriod(c) << " vol "
            << static_cast<unsigned>(_regs[8 + c] & 0x1fu);
    }
    out << " mixer $" << std::hex << static_cast<unsigned>(_regs[7]) << std::dec;
    if (_usedNoise) out << " noise-used";
    if (_usedEnvelope) out << " envelope-used";
    return out.str();
}
} // namespace matnes
