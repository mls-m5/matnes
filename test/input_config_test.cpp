#include "input_config.h"
#include "mls-unit-test/unittest.h"

#include <sstream>

namespace {
using namespace matnes::input;
}

TEST_SUIT_BEGIN(InputConfig)

TEST_CASE("Defaults: player 1 WASD + arrows, K = A, J = B; player 2 keypad; raw joysticks hat and buttons") {
    const Bindings b = defaults();
    EXPECT_EQ(b.players[0].keys[0], 'k');
    EXPECT_EQ(b.players[0].keys[1], 'j');
    EXPECT_EQ(b.players[0].keys[4], 'w');
    EXPECT_EQ(b.players[0].altKeys[4], (82 | (1 << 30))); // SDLK_UP as the alternative.
    EXPECT_EQ(buttonForKey(b.players[0], '\b').value(), 2u);           // Backspace = Select.
    EXPECT_EQ(buttonForKey(b.players[0], 229 | (1 << 30)).value(), 2u); // Right Shift = Select.
    EXPECT_EQ(buttonForKey(b.players[0], '\r').value(), 3u);           // Enter = Start.
    EXPECT_EQ(b.players[1].keys[4], (96 | (1 << 30)));                  // SDLK_KP_8.
    for (const auto &player : b.players) {
        for (std::size_t i = 0; i < 8; ++i) {
            EXPECT_TRUE(!isReservedKey(player.keys[i]) && !isReservedKey(player.altKeys[i]));
            for (const auto &other : b.players) {
                for (std::size_t j = 0; j < 8; ++j) {
                    if (&other == &player && j == i) continue;
                    EXPECT_TRUE(player.keys[i] != other.keys[j] || player.keys[i] == 0);
                }
            }
        }
    }
    EXPECT_TRUE(isReservedKey('f') && isReservedKey('p') && isReservedKey('\t') && isReservedKey('5') && isReservedKey('l'));
    EXPECT_TRUE(isReservedKey(58 | (1 << 30)) && isReservedKey(69 | (1 << 30))); // F1, F12.
    EXPECT_TRUE(!b.players[0].padCustom);
    EXPECT_TRUE((b.players[0].pad[3] == PadInput{PadInput::Kind::Button, 7, 0}));
    EXPECT_TRUE((b.players[1].pad[7] == PadInput{PadInput::Kind::Hat, 0, 2}));
    EXPECT_EQ(buttonForKey(b.players[0], 'j').value(), 1u);
    EXPECT_TRUE(!buttonForKey(b.players[0], 'q'));
}

TEST_CASE("Bindings survive a save/load round trip, including changed joystick inputs") {
    Bindings b = defaults();
    b.players[1].keys[3] = 'q';
    b.players[0].altKeys[0] = 'l';
    b.players[0].pad[0] = PadInput{PadInput::Kind::AxisMinus, 2, 0};
    b.players[1].pad[5] = PadInput{};
    b.players[0].padCustom = true;
    std::istringstream in(format(b));
    EXPECT_TRUE(parse(in) == b);
}

TEST_CASE("Malformed or unknown lines are skipped and keep the defaults") {
    std::istringstream in("p1.key.a 113\np3.key.a 1\np1.key.jump 5\np2.pad.b wobble:3\nnonsense\np1.pad.start axis+:4\n");
    const Bindings b = parse(in);
    EXPECT_EQ(b.players[0].keys[0], 'q');
    EXPECT_TRUE((b.players[1].pad[1] == defaults().players[1].pad[1]));
    EXPECT_TRUE((b.players[0].pad[3] == PadInput{PadInput::Kind::AxisPlus, 4, 0}));
    EXPECT_EQ(formatPadInput(PadInput{PadInput::Kind::Hat, 1, 8}), "hat:1:8");
    EXPECT_TRUE(!parsePadInput("hat:1"));
    EXPECT_TRUE(!parsePadInput("button:300"));
}

TEST_SUIT_END
