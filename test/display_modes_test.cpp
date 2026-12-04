#include "display_modes.h"
#include "mls-unit-test/unittest.h"

using namespace matnes::display;

TEST_SUIT_BEGIN(DisplayModes)

TEST_CASE("Names round-trip; bad text is refused") {
    EXPECT_EQ(name({1920, 1080, 60}), "1920x1080@60");
    EXPECT_TRUE(parse("1280x720@50") == Mode({1280, 720, 50}));
    EXPECT_TRUE(!parse("1280x720") && !parse("x@") && !parse("1280x720@") && !parse("axb@c") && !parse("0x720@60"));
}

TEST_CASE("Auto: a 4K TV at 30 Hz gets 1080p60; a fine desktop mode is kept") {
    const std::vector<Mode> tv{{3840, 2160, 30}, {3840, 2160, 24}, {1920, 1080, 60}, {1920, 1080, 50},
                               {1280, 720, 60}, {720, 576, 50}};
    EXPECT_TRUE(autoMode(tv, {3840, 2160, 30}) == Mode({1920, 1080, 60}));
    EXPECT_TRUE(!autoMode(tv, {1920, 1080, 60}));  // Already good: no mode switch.
    EXPECT_TRUE(!autoMode(tv, {1280, 720, 50}));   // 50 Hz is fine too (PAL).
    // A 1080p30 desktop with only 720p at 60 Hz: 720p60.
    EXPECT_TRUE(autoMode({{1920, 1080, 30}, {1280, 720, 60}}, {1920, 1080, 30}) == Mode({1280, 720, 60}));
    // Only 50 Hz below 4K: the largest 50 Hz mode.
    EXPECT_TRUE(autoMode({{3840, 2160, 30}, {1920, 1080, 50}, {1280, 720, 50}}, {3840, 2160, 30}) ==
                Mode({1920, 1080, 50}));
    // A 1440p60 monitor: nothing at 1080p or lower, so the smallest 60 Hz mode.
    EXPECT_TRUE(autoMode({{2560, 1440, 60}, {3840, 2160, 60}}, {3840, 2160, 30}) == Mode({2560, 1440, 60}));
    // Nothing better: keep the desktop.
    EXPECT_TRUE(!autoMode({{3840, 2160, 30}}, {3840, 2160, 30}));
}

TEST_CASE("The menu lists auto, desktop and each mode once") {
    const auto list = choices({{1920, 1080, 60}, {1920, 1080, 60}, {1280, 720, 60}});
    EXPECT_EQ(list.size(), 4u);
    EXPECT_EQ(list[0], "auto");
    EXPECT_EQ(list[1], "desktop");
    EXPECT_EQ(list[3], "1280x720@60");
}

TEST_SUIT_END
