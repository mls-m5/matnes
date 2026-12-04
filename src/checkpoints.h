#pragma once

#include "machine.h"
#include "recording.h"

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

// G: replays with checkpoints. A checkpoint file names pictures of a
// recording ("frame name" per line, `#` comments); at each one the replay
// records the deterministic core status, so runs on different platforms
// (native, WASM) or builds can be compared field by field.
namespace matnes::checkpoints {

struct Checkpoint {
    uint64_t frame = 0; // Pictures completed since the recording's start.
    std::string name;
};
std::vector<Checkpoint> parseCheckpoints(std::istream &input); // std::invalid_argument with line numbers.

// One line of key=value fields; no version or wall-clock data, so equal
// emulation gives equal text everywhere:
// CPU registers and cycle count, RAM hash, PRG-RAM hash ($6000-7FFF as
// mapped), mapper state (banks, IRQ counter), PPU registers and raster
// position, and the hash of the last completed palette-index picture
// (before any RGB conversion or shader).
std::string coreStatus(const Machine &machine);

struct Result {
    std::string text;        // "<frame> <name> <status>" per checkpoint.
    uint64_t pictures = 0;
};
// Prepares the machine for the recording (ROM/region check, start state),
// plays it and records the status at every checkpoint. Throws on mismatch.
Result replay(Machine &machine, const Recording &recording, const std::vector<Checkpoint> &checkpoints);

// First differing checkpoint line between two result texts, as a readable
// report ("" when equal): the checkpoint and the fields that differ.
std::string firstDifference(const std::string &expected, const std::string &actual);

// matnes-check replay --rom R --play REC.mnr --checkpoints CP.txt
//                     [--expect GOLDEN.txt] [--out ACTUAL.txt]
// Prints the checkpoint lines (or writes --out); with --expect, exit 1 and a
// first-difference report when they differ.
int runCommand(const std::vector<std::string> &args, std::ostream &out, std::ostream &err);
} // namespace matnes::checkpoints
