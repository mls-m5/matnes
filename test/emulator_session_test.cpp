#include "emulator_session.h"
#include "mls-unit-test/unittest.h"

#include <fstream>
#include <iterator>
#include <vector>

namespace {
using namespace matnes;

struct PaceResult {
    int pictures = 0;
    int callbacks = 0;
    int maxPerCallback = 0;
    int zeroCallbacks = 0;
};
PaceResult pace(double machineRate, double displayHz, double seconds) {
    FramePacer pacer(machineRate);
    PaceResult r;
    const int callbacks = static_cast<int>(seconds * displayHz);
    for (int i = 0; i < callbacks; ++i) {
        const int n = pacer.picturesFor(i / displayHz);
        r.pictures += n;
        ++r.callbacks;
        r.maxPerCallback = std::max(r.maxPerCallback, n);
        if (n == 0) ++r.zeroCallbacks;
    }
    return r;
}

std::vector<uint8_t> exampleRom() {
    std::ifstream file(MATNES_EXAMPLE_ROM, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
}

TEST_SUIT_BEGIN(EmulatorSession)

TEST_CASE("Picture rates follow the region clocks") {
    EXPECT_TRUE(std::abs(picturesPerSecond(ntscTiming) - 60.0988) < 0.001);
    EXPECT_TRUE(std::abs(picturesPerSecond(palTiming) - 50.0070) < 0.001);
}

TEST_CASE("60 Hz mode on a steady 60 Hz display: one new picture per refresh, no gaps or doubles") {
    const PaceResult r = pace(picturesPerSecond(ntscTiming), 60.0, 10.0);
    EXPECT_EQ(r.pictures, 600);
    EXPECT_EQ(r.maxPerCallback, 1);
    EXPECT_EQ(r.zeroCallbacks, 0);
    const PaceResult slow = pace(picturesPerSecond(ntscTiming), 59.94, 10.0);
    EXPECT_EQ(slow.maxPerCallback, 1);
    EXPECT_EQ(slow.zeroCallbacks, 0);
}

TEST_CASE("120 and 144 Hz displays present each picture more than once, never skip ahead") {
    const PaceResult r120 = pace(picturesPerSecond(ntscTiming), 120.0, 10.0);
    EXPECT_EQ(r120.maxPerCallback, 1);
    EXPECT_TRUE(r120.pictures >= 599 && r120.pictures <= 602);
    EXPECT_TRUE(std::abs(r120.callbacks - 2 * r120.pictures) <= 2);
    const PaceResult r144 = pace(picturesPerSecond(ntscTiming), 144.0, 10.0);
    EXPECT_EQ(r144.maxPerCallback, 1);
    EXPECT_TRUE(r144.pictures >= 599 && r144.pictures <= 602);
}

TEST_CASE("PAL 50 Hz mode on a 60 Hz display runs about 500 pictures in 600 refreshes") {
    const PaceResult r = pace(picturesPerSecond(palTiming), 60.0, 10.0);
    EXPECT_TRUE(r.pictures >= 498 && r.pictures <= 502);
    EXPECT_EQ(r.maxPerCallback, 1);
    const PaceResult r50 = pace(picturesPerSecond(palTiming), 50.0, 10.0);
    EXPECT_EQ(r50.pictures, 500);
    EXPECT_EQ(r50.zeroCallbacks, 0);
}

TEST_CASE("A late callback or hidden tab never causes a catch-up storm") {
    FramePacer pacer(60.0);
    EXPECT_EQ(pacer.picturesFor(0.0), 1);
    EXPECT_EQ(pacer.picturesFor(1.0 / 60), 1);
    EXPECT_EQ(pacer.picturesFor(5.0), FramePacer::maxPerCallback); // Five seconds hidden.
    EXPECT_EQ(pacer.picturesFor(5.0 + 1.0 / 60), 1);
    pacer.reset();
    EXPECT_EQ(pacer.picturesFor(100.0), 1); // Resume after pause: fresh start.
}

TEST_CASE("Session loads, paces pictures, releases input on pause and survives a bad ROM") {
    EmulatorSession session;
    const auto rom = exampleRom();
    ASSERT_TRUE(session.load(rom));
    EXPECT_TRUE(session.region() == Region::Ntsc);
    EXPECT_EQ(session.advance(0.0), 1);
    EXPECT_EQ(session.advance(1.0 / 60), 1);
    EXPECT_EQ(session.pictureNumber(), 2u);
    EXPECT_TRUE(session.frames() != nullptr);
    session.setButtons(0, button::a);
    session.setPaused(true);
    EXPECT_EQ(session.advance(10.0), 0);
    const auto &pads = dynamic_cast<const StandardControllers &>(session.machine()->controllers());
    EXPECT_EQ(pads.held(0), 0);          // Pause released the held buttons.
    session.setPaused(false);
    EXPECT_EQ(session.advance(20.0), 1); // No catch-up after the pause.

    EXPECT_TRUE(session.load(rom, RegionMode::Pal50));
    EXPECT_TRUE(session.region() == Region::Pal);
    EXPECT_TRUE(session.description().find("machine=pal") != std::string::npos);
    EXPECT_TRUE(session.load(rom, RegionMode::Profile));
    EXPECT_TRUE(session.region() == Region::Ntsc);

    const std::vector<uint8_t> garbage(64, 0x4e);
    EXPECT_TRUE(!session.load(garbage));
    EXPECT_TRUE(!session.loaded());
    EXPECT_TRUE(!session.error().empty());
    EXPECT_EQ(session.advance(30.0), 0);
    EXPECT_TRUE(session.frames() == nullptr);
}

TEST_SUIT_END
