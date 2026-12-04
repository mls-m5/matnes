#pragma once

#include <iosfwd>
#include <string>
#include <vector>

// H: matnes-check bench --rom PATH --input REPLAY.mnr [--frames 3600]
//                       [--warmup 300] [--out REPORT.txt]
// Plays the recording (holding its last input past its end) through the same
// EmulatorSession the frontends use, with the PPU and the audio mix on and no
// GL or vsync. Times every emulated picture after the warm-up and reports
// p50/p95/p99/max with the build, machine and ROM identity (no ROM content).
namespace matnes::bench {
int runCommand(const std::vector<std::string> &args, std::ostream &out, std::ostream &err);

// Percentile of sorted samples (nearest rank).
double percentile(const std::vector<double> &sorted, double fraction);
} // namespace matnes::bench
