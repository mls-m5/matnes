#pragma once

#include "board_profile.h"
#include "matnes_version.h"
#include <array>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace matnes {
class Machine;

// ST2 input recordings (.mnr), a small text format:
//
//   MATNES-RECORDING 1
//   rom-crc 03EC46AF          PRG+CHR CRC32, as for board profiles
//   region ntsc               ntsc | pal
//   emulator matnes-dev       informational
//   start cold                cold | state <base64 savestate on one line>
//   frames 1200               pictures covered by the recording
//   0 00 00                   from picture F (0-based): pad 1, pad 2 (hex masks)
//   10 10 00
//   12 00 00
//
// One line per picture where a mask changes; blank lines and `#` comments are
// ignored. Masks use the button::* bits (A=$01 ... Right=$80 as shifted out).
// Informational only: the matnes version that wrote the file (never checked).
inline constexpr const char *emulatorVersion = version;

struct InputChange {
    uint64_t frame = 0;
    std::array<uint8_t, 2> pads{};
    bool operator==(const InputChange &) const = default;
};

struct Recording {
    uint32_t romCrc = 0;
    Region region = Region::Ntsc;
    std::string emulator = emulatorVersion;
    std::optional<std::string> startState; // Raw savestate bytes; empty: cold start.
    uint64_t frames = 0;
    std::vector<InputChange> changes;      // Strictly increasing frames.

    // Masks in effect while picture `frame` (0-based) is emulated.
    std::array<uint8_t, 2> padsAt(uint64_t frame) const;
};

std::string formatRecording(const Recording &recording);
Recording parseRecording(std::istream &input); // std::invalid_argument with line numbers.

// Collects per-picture masks and keeps only the changes.
class InputRecorder {
public:
    void frame(uint64_t index, std::array<uint8_t, 2> pads);
    const std::vector<InputChange> &changes() const { return _changes; }
private:
    std::vector<InputChange> _changes;
};

// Checks that a recording belongs to the machine's ROM and region and, for a
// recording that starts from a savestate, loads it. Throws on mismatch.
void prepareMachineForRecording(Machine &machine, const Recording &recording);

std::string base64Encode(const std::string &bytes);
std::string base64Decode(const std::string &text);
} // namespace matnes
