#pragma once

#include "state_io.h"
#include <array>
#include <cstdint>
#include <string>

namespace matnes {
// Sunsoft 5B expansion audio (roadmap E3; nesdev "Sunsoft 5B audio"): the
// YM2149-style PSG inside the 5B, three square tone channels and a noise
// generator, mixed with fixed logarithmic volumes.
//
// The CPU writes the register number to $C000-$DFFF and the value to
// $E000-$FFFF (Fme7Mapper decodes them). A select byte with a non-zero high
// nibble disables data writes until the next select.
//
// Clocked from the CPU (clockCpu once per CPU cycle), never from the audio
// callback. An internal divider steps the generators every 16 CPU cycles; a
// tone channel toggles when its counter reaches the 12-bit period (0 acts
// as 1), so f = CPU_Hz / (32 * period). The phase runs on while a channel is
// muted. Noise: 17-bit LFSR (taps 0 and 3) stepped at half that rate with a
// 5-bit period. Mixer register 7: bits 0-2 disable tone A-C, bits 3-5 noise
// A-C (0 = enabled); a channel with both disabled outputs a constant high.
// Volume 0-15 is 3 dB per step, 0 silent. The envelope generator (volume
// bit 4, registers 11-13) is not implemented: Gimmick! does not use it
// (checked with a register trace); such a channel plays at volume 0.
class Sunsoft5bAudio {
public:
    // Output of one channel at volume 15, on the APU mix scale (a 2A03
    // pulse at volume 15 is about 0.149). An estimate, no hardware figure:
    // chosen so that Gimmick! (Japan)'s 5B voices, which use volumes 0-11,
    // have about the APU part's RMS at expansion level 1.0. The user scales
    // it with the expansion audio level (audio_output.h).
    static constexpr float channelScale = 1.2f;

    void writeSelect(uint8_t value) { _select = value; }
    void writeData(uint8_t value);
    void clockCpu();
    float output() const { return _output; }

    uint8_t reg(unsigned index) const { return _regs[index & 15u]; }
    uint16_t tonePeriod(unsigned channel) const;
    bool toneHigh(unsigned channel) const { return _tone[channel % 3]; }
    bool usedEnvelope() const { return _usedEnvelope; }
    bool usedNoise() const { return _usedNoise; }

    void saveState(StateWriter &out) const;
    void loadState(StateReader &in);
    std::string describe() const;

private:
    void updateOutput();

    uint8_t _select = 0;
    std::array<uint8_t, 16> _regs{};
    uint8_t _divider = 0;
    std::array<uint16_t, 3> _toneCounter{};
    std::array<bool, 3> _tone{};
    uint8_t _noiseCounter = 0;
    bool _noiseHalf = false;
    uint32_t _lfsr = 1;
    float _output = 0.0f;
    // Debug flags: set when the program enables what is not modelled or
    // used rarely, to verify a game's register trace.
    bool _usedEnvelope = false;
    bool _usedNoise = false;
};
} // namespace matnes
