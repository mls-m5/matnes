#include "assembler_rom.h"
#include "emulator_session.h"
#include "mls-unit-test/unittest.h"
#include "nes_ppu.h"
#include "savestate.h"

#include <algorithm>
#include <fstream>
#include <vector>

// LAT: pictures from a press to the first shown picture that reflects it,
// with the TROM latency program (backdrop white while A is held).
namespace {
using namespace matnes;

cartrige::RomData latencyRom() {
    std::ifstream source(MATNES_TROM_LATENCY);
    return assembleNrom(source);
}

bool white(const EmulatorSession &session) {
    return session.frames()->completed()[120 * ScreenFrames::width + 128] == nesRgbPalette()[0x30];
}

// Steps after setting A until the shown picture is white (1 = the first picture).
int latency(int runAhead) {
    EmulatorSession session;
    session.setRunAhead(runAhead);
    if (!session.load(latencyRom())) return -1;
    for (int i = 0; i < 20; ++i) session.stepPicture();
    if (white(session)) return -2;
    session.setButtons(0, button::a);
    for (int steps = 1; steps <= 10; ++steps) {
        session.stepPicture();
        if (white(session)) return steps;
    }
    return -3;
}

struct Outcome {
    uint64_t hash;
    std::size_t samples;
};
Outcome play(int runAhead) {
    EmulatorSession session;
    session.setAudioRate(48000);
    session.setRunAhead(runAhead);
    session.load(latencyRom());
    std::vector<float> drain(8192);
    std::size_t samples = 0;
    for (int picture = 0; picture < 120; ++picture) {
        session.setButtons(0, (picture / 7) % 2 ? button::a : 0);
        session.stepPicture();
        while (session.audioAvailable() > 0) {
            samples += session.readAudio({drain.data(), std::min(drain.size(), session.audioAvailable())});
        }
    }
    return {machineHash(*session.machine()), samples};
}
}

TEST_SUIT_BEGIN(Latency)

TEST_CASE("A game-like press shows in the 2nd picture, the 1st with run-ahead") {
    EXPECT_EQ(latency(0), 2);
    EXPECT_EQ(latency(1), 1);
    EXPECT_EQ(latency(2), 1); // Cannot show before the first picture after the press.
}

TEST_CASE("Run-ahead never changes the real game: same machine hash and audio") {
    const Outcome plain = play(0), ahead1 = play(1), ahead2 = play(2);
    EXPECT_EQ(ahead1.hash, plain.hash);
    EXPECT_EQ(ahead2.hash, plain.hash);
    EXPECT_EQ(ahead2.samples, plain.samples);
}

TEST_SUIT_END
