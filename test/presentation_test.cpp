#include "assembler_rom.h"
#include "emulator_session.h"
#include "mls-unit-test/unittest.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <vector>

// Roadmap F: injected display timestamps through the real session and
// machine; present() stands for one display refresh showing the newest picture.
namespace {
using namespace matnes;

cartrige::RomData controllerRom() {
    std::ifstream source(MATNES_TROM_CONTROLLER);
    return assembleNrom(source);
}

struct Run {
    PresentationStats stats;
    int maxPerRefresh = 0;
    bool blended = false; // session.blendPictures() at the end (Auto).
};
Run simulate(RegionMode mode, double displayHz, double seconds, double lateAt = -1, double lateBy = 0) {
    EmulatorSession session;
    if (!session.load(controllerRom(), mode)) throw std::runtime_error(session.error());
    PresentationLog log;
    Run run;
    const int refreshes = static_cast<int>(seconds * displayHz + 0.5);
    double shift = 0;
    for (int i = 0; i < refreshes; ++i) {
        const double now = i / displayHz;
        if (lateAt >= 0 && shift == 0 && now >= lateAt) shift = lateBy; // One late callback / hidden tab.
        run.maxPerRefresh = std::max(run.maxPerRefresh, session.advance(now + shift));
        log.present(session.pictureNumber());
    }
    run.stats = log.stats();
    run.blended = session.blendPictures();
    return run;
}
}

TEST_SUIT_BEGIN(Presentation)

TEST_CASE("60 Hz mode on a steady 60 Hz display: 600 new pictures in 600 presentations, no gaps or repeats") {
    const Run r = simulate(RegionMode::Hz60, 60.0, 10.0);
    EXPECT_EQ(r.stats.presentations, 600u);
    EXPECT_EQ(r.stats.newPictures, 600u);
    EXPECT_EQ(r.stats.repeats, 0u);
    EXPECT_EQ(r.stats.skipped, 0u);
}

TEST_CASE("60 Hz mode at 120 and 144 Hz: every picture shown, presentations about 2x and 2.4x") {
    // 2 s each (Debug builds are slow); the 10 s cases below are the roadmap's.
    const Run r120 = simulate(RegionMode::Hz60, 120.0, 2.0);
    EXPECT_EQ(r120.stats.skipped, 0u);
    EXPECT_TRUE(r120.stats.newPictures >= 120 && r120.stats.newPictures <= 122);
    EXPECT_TRUE(r120.stats.presentations >= 2 * r120.stats.newPictures - 2 &&
                r120.stats.presentations <= 2 * r120.stats.newPictures + 1);
    const Run r144 = simulate(RegionMode::Hz60, 144.0, 2.0);
    EXPECT_EQ(r144.stats.skipped, 0u);
    EXPECT_TRUE(r144.stats.newPictures >= 120 && r144.stats.newPictures <= 122);
    EXPECT_EQ(r144.maxPerRefresh, 1);
}

TEST_CASE("PAL mode at 50, 60 and 100 Hz: 500 pictures in ten seconds, none skipped") {
    const Run r50 = simulate(RegionMode::Pal50, 50.0, 2.0);
    EXPECT_EQ(r50.stats.newPictures, 100u);
    EXPECT_EQ(r50.stats.repeats, 0u);
    const Run r60 = simulate(RegionMode::Pal50, 60.0, 10.0);
    EXPECT_EQ(r60.stats.presentations, 600u);
    EXPECT_TRUE(r60.stats.newPictures >= 499 && r60.stats.newPictures <= 501);
    EXPECT_EQ(r60.stats.skipped, 0u);
    const Run r100 = simulate(RegionMode::Pal50, 100.0, 2.0);
    EXPECT_TRUE(r100.stats.newPictures >= 99 && r100.stats.newPictures <= 101);
    EXPECT_EQ(r100.stats.skipped, 0u);
}

TEST_CASE("A late callback or a hidden tab never causes a catch-up storm") {
    const Run late = simulate(RegionMode::Hz60, 60.0, 2.0, 1.0, 0.1); // One 100 ms late refresh.
    EXPECT_TRUE(late.maxPerRefresh <= FramePacer::maxPerCallback);
    EXPECT_TRUE(late.stats.skipped <= 1u);
    const Run hidden = simulate(RegionMode::Hz60, 60.0, 2.0, 1.0, 30.0); // 30 s without callbacks.
    EXPECT_TRUE(hidden.maxPerRefresh <= FramePacer::maxPerCallback);
    EXPECT_TRUE(hidden.stats.newPictures <= 121u); // No 30 s worth of pictures.
}

TEST_CASE("PAL locked to the display: one PAL picture per refresh at 50/60 Hz, every other at 100/120 Hz") {
    const Run r60 = simulate(RegionMode::PalLocked, 60.0, 10.0);
    EXPECT_EQ(r60.stats.presentations, 600u);
    EXPECT_EQ(r60.stats.newPictures, 600u); // About 20 % faster than PAL, without judder.
    EXPECT_EQ(r60.stats.repeats, 0u);
    EXPECT_EQ(r60.stats.skipped, 0u);
    const Run r50 = simulate(RegionMode::PalLocked, 50.0, 2.0);
    EXPECT_EQ(r50.stats.newPictures, 100u);
    EXPECT_EQ(r50.stats.repeats, 0u);
    const Run r120 = simulate(RegionMode::PalLocked, 120.0, 2.0);
    EXPECT_TRUE(r120.stats.newPictures >= 119 && r120.stats.newPictures <= 121);
    EXPECT_EQ(r120.stats.skipped, 0u);
    EXPECT_EQ(r120.maxPerRefresh, 1);
    const Run r100 = simulate(RegionMode::PalLocked, 100.0, 2.0);
    EXPECT_TRUE(r100.stats.newPictures >= 99 && r100.stats.newPictures <= 101);
}

TEST_CASE("Slow displays (30, 29.97, 25 Hz) keep full speed with several pictures per refresh, blended") {
    // A 4K TV at 30 Hz on a Pi 4 used to run the game at half speed.
    // Emulated pictures = shown ones + the ones in between (blended, logged as skipped).
    const auto emulated = [](const Run &run) { return static_cast<double>(run.stats.newPictures + run.stats.skipped); };
    for (const double hz : {30.0, 29.97, 25.0}) {
        const Run ntsc = simulate(RegionMode::Hz60, hz, 4.0);
        EXPECT_TRUE(emulated(ntsc) >= 234 && emulated(ntsc) <= 242); // 60.1 pictures/s * 4 s: full speed.
        EXPECT_TRUE(ntsc.maxPerRefresh <= 3);                        // 2, or 2-3 at 25 Hz: no storm.
        EXPECT_TRUE(ntsc.blended);
        const Run locked = simulate(RegionMode::PalLocked, hz, 4.0);
        EXPECT_EQ(locked.maxPerRefresh, 2); // Exactly two PAL pictures per refresh.
        EXPECT_TRUE(std::abs(emulated(locked) - 2 * hz * 4.0) <= 3.0);
        EXPECT_TRUE(locked.blended);
    }
    const Run pal = simulate(RegionMode::Pal50, 25.0, 4.0);
    EXPECT_TRUE(emulated(pal) >= 196 && emulated(pal) <= 201);
    EXPECT_EQ(pal.maxPerRefresh, 2);
    // At 60 Hz nothing changes: one picture per refresh, never blended.
    const Run normal = simulate(RegionMode::Hz60, 60.0, 2.0);
    EXPECT_EQ(normal.maxPerRefresh, 1);
    EXPECT_TRUE(!normal.blended);
    const Run palAt60 = simulate(RegionMode::PalLocked, 60.0, 2.0);
    EXPECT_TRUE(!palAt60.blended);
}

TEST_CASE("Presentation defaults come from the board profile hint; unknown PAL dumps get PAL locked") {
    BoardProfile palOnNtsc;
    palOnNtsc.region = Region::Pal;
    palOnNtsc.presentation = PresentationHint::NtscMachine;
    BoardProfile gimmick;
    gimmick.region = Region::Pal;
    gimmick.presentation = PresentationHint::PalLocked;
    BoardProfile unknownPal;
    unknownPal.region = Region::Pal;
    BoardProfile ntsc;
    EXPECT_TRUE(resolveMode(RegionMode::Auto, &palOnNtsc) == RegionMode::Hz60);
    EXPECT_TRUE(resolveMode(RegionMode::Auto, &gimmick) == RegionMode::PalLocked);
    EXPECT_TRUE(resolveMode(RegionMode::Auto, &unknownPal) == RegionMode::PalLocked);
    EXPECT_TRUE(resolveMode(RegionMode::Auto, &ntsc) == RegionMode::Hz60);
    EXPECT_TRUE(resolveMode(RegionMode::Pal50, &gimmick) == RegionMode::Pal50); // The user can always choose.
    EXPECT_TRUE(resolveMode(RegionMode::Auto, nullptr) == RegionMode::Hz60);
}

TEST_CASE("PAL locked at 60 Hz resamples audio to real time: 3 s give 144000 samples, not 172800") {
    EmulatorSession session;
    session.setAudioRate(48000);
    ASSERT_TRUE(session.load(controllerRom(), RegionMode::PalLocked));
    EXPECT_TRUE(session.region() == Region::Pal);
    std::vector<float> drain(8192);
    std::size_t samples = 0;
    for (int i = 0; i < 180; ++i) { // 3 s.
        session.advance(i / 60.0);
        while (session.audioAvailable() > 0) {
            samples += session.readAudio({drain.data(), std::min(drain.size(), session.audioAvailable())});
        }
    }
    EXPECT_TRUE(std::abs(static_cast<double>(samples) - 144000.0) < 144000.0 * 0.006);
    EXPECT_TRUE(std::abs(session.audio()->speed() - 60.0 / 50.007) < 0.01);
}

TEST_CASE("Presentation log and stage timing arithmetic") {
    PresentationLog log;
    for (uint64_t n : {1ull, 1ull, 2ull, 4ull, 4ull, 5ull}) log.present(n);
    EXPECT_EQ(log.stats().presentations, 6u);
    EXPECT_EQ(log.stats().newPictures, 4u);
    EXPECT_EQ(log.stats().repeats, 2u);
    EXPECT_EQ(log.stats().skipped, 1u);
    StageTiming timing;
    for (int i = 1; i <= 100; ++i) timing.add(i * 0.1); // 0.1 .. 10.0 ms.
    EXPECT_TRUE(std::abs(timing.mean() - 5.05) < 1e-9);
    EXPECT_TRUE(std::abs(timing.percentile(0.95) - 9.6) < 0.11);
    EXPECT_TRUE(std::abs(timing.max() - 10.0) < 1e-9);
}

TEST_SUIT_END
