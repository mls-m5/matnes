#include "assembler_rom.h"
#include "audio_output.h"
#include "emulator_session.h"
#include "mls-unit-test/unittest.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <vector>

namespace {
using namespace matnes;
using namespace matnes::audio;

constexpr double ntscCpuHz = 236250000.0 / 11.0 / 12.0; // 1789772.73
constexpr double palCpuHz = 53203425.0 / 2.0 / 16.0;    // 1662607.03

bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

uint64_t samplesForOneSecond(double cpuHz, unsigned rate) {
    PcmGenerator pcm(cpuHz, rate, 1 << 17);
    const auto cycles = static_cast<uint64_t>(std::llround(cpuHz));
    for (uint64_t i = 0; i < cycles; ++i) pcm.onCpuCycle(0.0f);
    return pcm.samplesProduced();
}
}

TEST_SUIT_BEGIN(AudioOutput)

TEST_CASE("Mixer tables follow the nesdev pulse/TND formula") {
    EXPECT_TRUE(mix(0, 0, 0, 0, 0) == 0.0f);
    EXPECT_TRUE(near(mix(15, 15, 0, 0, 0), 95.52 / (8128.0 / 30 + 100), 1e-6));
    EXPECT_TRUE(near(mix(15, 0, 0, 0, 0), 95.52 / (8128.0 / 15 + 100), 1e-6));
    EXPECT_TRUE(near(mix(0, 0, 15, 15, 127), 163.67 / (24329.0 / 202 + 100), 1e-6));
    EXPECT_TRUE(near(mix(0, 0, 1, 0, 0), 163.67 / (24329.0 / 3 + 100), 1e-6)); // Triangle weighs 3, noise 2, DMC 1.
    EXPECT_TRUE(near(mix(0, 0, 0, 1, 0), 163.67 / (24329.0 / 2 + 100), 1e-6));
}

TEST_CASE("One emulated second gives the sample rate within one sample, NTSC and PAL") {
    EXPECT_TRUE(near(static_cast<double>(samplesForOneSecond(ntscCpuHz, 48000)), 48000, 1));
    EXPECT_TRUE(near(static_cast<double>(samplesForOneSecond(palCpuHz, 48000)), 48000, 1));
    EXPECT_TRUE(near(static_cast<double>(samplesForOneSecond(ntscCpuHz, 44100)), 44100, 1));
}

TEST_CASE("A synthetic 1 kHz square keeps its frequency through the box filter and DC blocker") {
    PcmGenerator pcm(ntscCpuHz, 48000, 1 << 17);
    const double halfPeriod = ntscCpuHz / 2000.0;
    const auto cycles = static_cast<uint64_t>(ntscCpuHz);
    for (uint64_t i = 0; i < cycles; ++i) {
        const bool high = static_cast<uint64_t>(static_cast<double>(i) / halfPeriod) % 2 == 0;
        pcm.onCpuCycle(high ? 0.25f : 0.0f);
    }
    std::vector<float> out(pcm.ring().size());
    pcm.ring().pop(out);
    int crossings = 0;
    for (std::size_t i = 1; i < out.size(); ++i) crossings += (out[i - 1] < 0) != (out[i] < 0);
    EXPECT_TRUE(crossings >= 1996 && crossings <= 2002);
    EXPECT_TRUE(pcm.peak() > 0.2f && pcm.peak() <= 1.0f);
}

TEST_CASE("Ring buffer counts overflow and underflow and pads with the last sample") {
    SampleRing ring(4);
    for (float v : {1.f, 2.f, 3.f, 4.f, 5.f}) ring.push(v);
    EXPECT_EQ(ring.overflows(), 1u);
    std::vector<float> out(6);
    EXPECT_EQ(ring.pop(out), 4u);
    EXPECT_TRUE(out[0] == 2.f && out[3] == 5.f && out[4] == 5.f && out[5] == 5.f);
    EXPECT_EQ(ring.underflows(), 1u);
}

TEST_CASE("Speed follower nudges the output rate by at most 0.5 percent") {
    PcmGenerator pcm(ntscCpuHz, 48000, 1 << 17);
    pcm.setBacklog(0, 2400);            // Device starving: produce more.
    EXPECT_TRUE(near(pcm.rateAdjust(), 1.005, 1e-9));
    pcm.setBacklog(100000, 2400);       // Far too much queued: produce less.
    EXPECT_TRUE(near(pcm.rateAdjust(), 0.995, 1e-9));
    pcm.setBacklog(2400, 2400);
    EXPECT_TRUE(near(pcm.rateAdjust(), 1.0, 1e-9));
    pcm.setBacklog(0, 2400);
    const auto cycles = static_cast<uint64_t>(ntscCpuHz);
    for (uint64_t i = 0; i < cycles; ++i) pcm.onCpuCycle(0.0f);
    EXPECT_TRUE(near(static_cast<double>(pcm.samplesProduced()), 48240, 1));
}

TEST_CASE("Session produces audible PCM from the APU TROM and empties the queue on pause") {
    EmulatorSession session;
    session.setAudioRate(48000);
    // assembleFile: apu.asm includes ../lib/trom.asm and font.chr.
    ASSERT_TRUE(session.load(buildNromAssembly(assembleFile(MATNES_TROM_APU))));
    std::vector<float> drained(4096);
    std::size_t total = 0;
    float peak = 0;
    for (int picture = 0; picture < 120; ++picture) {
        ASSERT_TRUE(session.stepPicture());
        while (session.audioAvailable() > 0) {
            const std::size_t n = std::min(session.audioAvailable(), drained.size());
            session.readAudio({drained.data(), n});
            for (std::size_t i = 0; i < n; ++i) peak = std::max(peak, std::abs(drained[i]));
            total += n;
        }
    }
    // Samples follow emulated time exactly: every CPU cycle run since load.
    const double emulated = static_cast<double>(session.machine()->clocks().cpuCycles) / ntscCpuHz;
    EXPECT_TRUE(near(static_cast<double>(total), 48000.0 * emulated, 2));
    EXPECT_TRUE(peak > 0.05f);
    EXPECT_EQ(session.audio()->ring().overflows(), 0u);
    session.stepPicture();
    EXPECT_TRUE(session.audioAvailable() > 0);
    session.setPaused(true);
    EXPECT_EQ(session.audioAvailable(), 0u);
}

TEST_SUIT_END
