#include "assembler_rom.h"
#include "audio_output.h"
#include "emulator_session.h"
#include "state_io.h"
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

TEST_CASE("The cached mixer equals mixApu on every cycle, across writes and loadState") {
    Apu2A03 apu(Region::Ntsc);
    ApuMixer mixer;
    unsigned differences = 0;
    const auto run = [&](unsigned cycles) {
        for (unsigned i = 0; i < cycles; ++i) {
            apu.clockCpu();
            differences += mixer(apu) != mixApu(apu);
        }
    };
    apu.writeRegister(0x4015, 0x1f);
    apu.writeRegister(0x4000, 0x9f); // Pulse 1: duty 50 %, constant volume 15.
    apu.writeRegister(0x4002, 0x40);
    apu.writeRegister(0x4003, 0x08);
    apu.writeRegister(0x4004, 0x58); // Pulse 2: decaying envelope, sweep below.
    apu.writeRegister(0x4005, 0x9a);
    apu.writeRegister(0x4006, 0x80);
    apu.writeRegister(0x4007, 0x10);
    apu.writeRegister(0x4008, 0x81); // Triangle.
    apu.writeRegister(0x400a, 0x30);
    apu.writeRegister(0x400b, 0x08);
    apu.writeRegister(0x400c, 0x3a); // Noise.
    apu.writeRegister(0x400e, 0x84);
    apu.writeRegister(0x400f, 0x08);
    apu.writeRegister(0x4011, 0x40); // DMC level.
    run(60000);
    StateWriter saved;
    apu.saveState(saved);
    apu.writeRegister(0x4011, 0x10);
    run(1000);
    StateReader reader(saved.data());
    apu.loadState(reader); // Back to level 0x40: the cache must notice.
    differences += mixer(apu) != mixApu(apu);
    apu.writeRegister(0x4015, 0x00); // Lengths cleared: silence but DMC.
    run(30000);
    EXPECT_EQ(differences, 0u);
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
    // The follower is low-pass filtered (one call moves it 5 % of the way),
    // so repeat a report until it settles; it never leaves +-0.5 %.
    const auto settle = [&pcm](std::size_t queued) {
        for (int i = 0; i < 400; ++i) {
            pcm.setBacklog(queued, 2400);
            EXPECT_TRUE(pcm.rateAdjust() >= 0.995 - 1e-12 && pcm.rateAdjust() <= 1.005 + 1e-12);
        }
    };
    pcm.setBacklog(0, 2400);            // One report moves only part of the way.
    EXPECT_TRUE(pcm.rateAdjust() > 1.0 && pcm.rateAdjust() < 1.001);
    settle(0);                          // Device starving: produce more.
    EXPECT_TRUE(near(pcm.rateAdjust(), 1.005, 1e-6));
    settle(100000);                     // Far too much queued: produce less.
    EXPECT_TRUE(near(pcm.rateAdjust(), 0.995, 1e-6));
    settle(2400);
    EXPECT_TRUE(near(pcm.rateAdjust(), 1.0, 1e-6));
    settle(0);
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

TEST_CASE("Display frame-time jitter does not reach the pitch (PAL locked and 60 Hz)") {
    // Regression: the locked audio speed followed the pacer's jittery display
    // estimate, so +-2 ms frame jitter bent every note by up to a whole tone.
    for (const auto mode : {RegionMode::PalLocked, RegionMode::Hz60}) {
        EmulatorSession session;
        session.setAudioRate(48000);
        ASSERT_TRUE(session.load(buildNromAssembly(assembleFile(MATNES_TROM_APU)), mode));
        uint32_t seed = 12345;
        const auto jitter = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return (static_cast<double>(seed >> 8) / 16777216.0 - 0.5) * 0.004; // +-2 ms.
        };
        double now = 0.0;
        double queued = 2400.0;
        double low = 10.0, high = 0.0, previous = 0.0, largestStep = 0.0;
        std::vector<float> samples;
        for (int picture = 0; picture < 900; ++picture) {
            const double interval = 1.0 / 60.0 + jitter();
            now += interval;
            queued = std::max(0.0, queued - interval * 48000.0);
            session.advance(now);
            session.setAudioBacklog(static_cast<std::size_t>(queued) + session.audioAvailable(), 2400);
            samples.resize(session.audioAvailable());
            session.readAudio(samples);
            queued += static_cast<double>(samples.size());
            const double pitch = session.audio()->speed() / session.audio()->rateAdjust();
            if (picture >= 600) { // After the slow display average has settled.
                low = std::min(low, pitch);
                high = std::max(high, pitch);
                if (previous > 0.0) largestStep = std::max(largestStep, std::abs(pitch / previous - 1.0));
            }
            previous = pitch;
        }
        const double cents = 1200.0 * std::log2(high / low);
        EXPECT_LT(cents, 12.0);
        EXPECT_LT(largestStep, 0.0005); // Under 1 cent between pictures.
        if (mode == RegionMode::PalLocked) EXPECT_TRUE(near(low, 60.0 / 50.007, 0.01)); // Display / PAL rate.
    }
}

TEST_CASE("Start-up hitches do not start the locked music low") {
    // Regression: the first slow pictures (window, mode set) went into the
    // display average, so PAL-locked music started low and slid up to pitch.
    EmulatorSession session;
    session.setAudioRate(48000);
    ASSERT_TRUE(session.load(buildNromAssembly(assembleFile(MATNES_TROM_APU)), RegionMode::PalLocked));
    const double target = 60.0 / 50.007;
    double now = 0.0;
    double worst = 0.0;
    for (int picture = 0; picture < 600; ++picture) {
        now += picture < 3 ? 0.15 : picture < 6 ? 0.05 : 1.0 / 60.0; // Hitches, then a steady 60 Hz.
        session.advance(now);
        std::vector<float> samples(session.audioAvailable());
        session.readAudio(samples);
        if (picture >= 30) worst = std::max(worst, std::abs(session.audio()->speed() / target - 1.0));
    }
    EXPECT_LT(worst, 0.01); // Within 1 % (17 cents) after half a second.
}

TEST_SUIT_END
