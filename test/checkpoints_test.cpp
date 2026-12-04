#include "checkpoints.h"
#include "mls-unit-test/unittest.h"

#include <sstream>

namespace {
using namespace matnes::checkpoints;
}

TEST_SUIT_BEGIN(Checkpoints)

TEST_CASE("Checkpoint files have increasing frames, optional names and comments") {
    std::istringstream good("# header\n0 start\n\n30\n90 end # last\n");
    const auto list = parseCheckpoints(good);
    ASSERT_TRUE(list.size() == 3u);
    EXPECT_EQ(list[1].frame, 30u);
    EXPECT_EQ(list[1].name, "frame30");
    EXPECT_EQ(list[2].name, "end");
    std::istringstream backwards("10 a\n5 b\n");
    bool threw = false;
    try {
        parseCheckpoints(backwards);
    } catch (const std::invalid_argument &e) {
        threw = std::string(e.what()).find("line 2") != std::string::npos;
    }
    EXPECT_TRUE(threw);
}

TEST_CASE("The first difference names the checkpoint and every differing field") {
    const std::string expected = "0 start pc=C000 ram=AA\n30 mid pc=C100 ram=BB picture=CC\n";
    EXPECT_EQ(firstDifference(expected, expected), "");
    const std::string actual = "0 start pc=C000 ram=AA\n30 mid pc=C101 ram=BB picture=CD\n";
    EXPECT_EQ(firstDifference(expected, actual),
              "first difference at checkpoint mid (frame 30):\n  pc: expected C100, got C101\n"
              "  picture: expected CC, got CD\n");
    EXPECT_EQ(firstDifference(expected, "0 start pc=C000 ram=AA\n"), "missing checkpoint: 30 mid pc=C100 ram=BB picture=CC\n");
}

TEST_SUIT_END
