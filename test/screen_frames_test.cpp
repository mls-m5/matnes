#include "mls-unit-test/unittest.h"
#include "screen_frames.h"

#include <chrono>
#include <stdexcept>

using matnes::ScreenFrames;
using matnes::ScreenTestPattern;
using namespace std::chrono_literals;

TEST_SUIT_BEGIN(ScreenFramesTest)

TEST_CASE("Writing scanlines does not change the completed image before publish") {
    ScreenFrames frames;
    const ScreenFrames::Pixel first{1, 2, 3, 255};
    const ScreenFrames::Pixel second{4, 5, 6, 255};
    frames.scanline(0).front() = first;
    frames.scanline(ScreenFrames::height - 1).back() = first;
    EXPECT_EQ(frames.number(), 0u);
    EXPECT_TRUE(frames.completed().front() != first);

    frames.publish();
    EXPECT_EQ(frames.number(), 1u);
    EXPECT_TRUE(frames.completed().front() == first);
    EXPECT_TRUE(frames.completed().back() == first);

    frames.scanline(0).front() = second;
    frames.scanline(ScreenFrames::height - 1).back() = second;
    EXPECT_TRUE(frames.completed().front() == first);
    EXPECT_TRUE(frames.completed().back() == first);
    frames.publish();
    EXPECT_EQ(frames.number(), 2u);
    EXPECT_TRUE(frames.completed().front() == second);
    EXPECT_TRUE(frames.completed().back() == second);
    EXPECT_THROW(frames.scanline(ScreenFrames::height), std::out_of_range);
}

TEST_CASE("Each completed test image moves the pattern one pixel to the right") {
    ScreenTestPattern pattern;
    const auto now = ScreenTestPattern::Clock::time_point{};
    EXPECT_TRUE(pattern.advance(now));
    constexpr int offset = 40 * ScreenFrames::width + 8;
    const auto oldLeft = pattern.frames().completed().at(offset - 1);
    const auto oldRight = pattern.frames().completed().at(offset);
    EXPECT_TRUE(oldLeft != oldRight);
    EXPECT_FALSE(pattern.advance(now + 8ms));
    EXPECT_EQ(pattern.frames().number(), 1u);
    EXPECT_TRUE(pattern.advance(now + 17ms));
    EXPECT_EQ(pattern.frames().number(), 2u);
    EXPECT_TRUE(pattern.frames().completed().at(offset) == oldLeft);
    EXPECT_TRUE(pattern.frames().completed().at(offset + 1) == oldRight);
}

TEST_SUIT_END
