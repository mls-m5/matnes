#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace matnes {
// Region is a property of the machine (the console), not of the mapper.
// Board/ROM detection lives in the board profile (B5); Machine takes the result.
enum class Region : uint8_t { Ntsc, Pal };

// Per-region APU constants in CPU cycles, from nesdev "APU Noise", "APU DMC"
// and "APU Frame Counter". Not consumed yet: the APU is E1/E2.
struct ApuTables {
    std::array<uint16_t, 16> noisePeriods;
    std::array<uint16_t, 16> dmcRates;
    // Frame counter step points: quarter frames 1..3 and the 4-step IRQ cycle,
    // plus the final step of 5-step mode.
    std::array<uint32_t, 4> fourStep;
    uint32_t fiveStepLast;
};

// Integer clocking: the master clock is never divided into a float rate.
// Every CPU cycle adds cpuDivider to the PPU phase; each ppuDivider spent
// is one dot. NTSC 12/4 = exactly 3 dots; PAL 16/5 = 3.2 dots.
struct TimingProfile {
    Region region;
    // Master clock in Hz as an exact fraction (both are non-integer).
    uint64_t masterHzNumerator;
    uint64_t masterHzDenominator;
    uint32_t cpuDivider;
    uint32_t ppuDivider;
    uint16_t scanlines;  // Per frame, including vblank and pre-render.
    bool oddFrameSkip;   // NTSC drops one dot on odd frames when rendering.
    ApuTables apuTables;
};

inline constexpr TimingProfile ntscTiming{
    Region::Ntsc, 236'250'000, 11, 12, 4, 262, true,
    {{4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068},
     {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54},
     {7457, 14913, 22371, 29829}, 37281}};

inline constexpr TimingProfile palTiming{
    Region::Pal, 53'203'425, 2, 16, 5, 312, false,
    {{4, 8, 14, 30, 60, 88, 118, 148, 188, 236, 354, 472, 708, 944, 1890, 3778},
     {398, 354, 316, 298, 276, 236, 210, 198, 176, 148, 132, 118, 98, 78, 66, 50},
     {8313, 16627, 24939, 33253}, 41565}};

constexpr const TimingProfile &timingFor(Region region) {
    return region == Region::Pal ? palTiming : ntscTiming;
}

constexpr std::string_view regionName(Region region) { return region == Region::Pal ? "pal" : "ntsc"; }
constexpr std::optional<Region> parseRegion(std::string_view name) {
    if (name == "ntsc") return Region::Ntsc;
    if (name == "pal") return Region::Pal;
    return std::nullopt;
}

// Smallest whole number of CPU cycles lasting at least `milliseconds`.
constexpr uint64_t cpuCyclesForMilliseconds(const TimingProfile &timing, uint64_t milliseconds) {
    const uint64_t numerator = timing.masterHzNumerator * milliseconds;
    const uint64_t denominator = timing.masterHzDenominator * timing.cpuDivider * 1000u;
    return (numerator + denominator - 1u) / denominator;
}

// One CPU cycle of the PPU phase accumulator: returns the dots to run now and
// keeps the remainder in `phase` across instructions, DMA and frames.
constexpr unsigned ppuDotsForCpuCycle(const TimingProfile &timing, uint32_t &phase) {
    phase += timing.cpuDivider;
    unsigned dots = 0;
    while (phase >= timing.ppuDivider) {
        phase -= timing.ppuDivider;
        ++dots;
    }
    return dots;
}
} // namespace matnes
