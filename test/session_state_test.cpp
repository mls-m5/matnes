#include "assembler_rom.h"
#include "emulator_session.h"
#include "mls-unit-test/unittest.h"
#include "savestate.h"

#include <fstream>
#include <sstream>

namespace {
using namespace matnes;

cartrige::RomData controllerRom() {
    std::ifstream source(MATNES_TROM_CONTROLLER);
    return assembleNrom(source);
}
uint8_t ram(const EmulatorSession &s, uint16_t address) { return s.machine()->peek(address).value(); }
void runPictures(EmulatorSession &s, int pictures) {
    for (int i = 0; i < pictures; ++i) s.stepPicture();
}
}

TEST_SUIT_BEGIN(SessionState)

TEST_CASE("Quick slots save and restore the whole machine between pictures") {
    EmulatorSession s;
    ASSERT_TRUE(s.load(controllerRom()));
    s.setButtons(0, button::b);
    runPictures(s, 30);
    EXPECT_TRUE(!s.loadSlot(3)); // Empty slot.
    ASSERT_TRUE(s.saveSlot(3));
    const uint8_t x = ram(s, 0x13);
    const uint64_t hash = machineHash(*s.machine());
    runPictures(s, 20);
    EXPECT_TRUE(ram(s, 0x13) != x);
    ASSERT_TRUE(s.loadSlot(3));
    EXPECT_EQ(ram(s, 0x13), x);
    EXPECT_EQ(machineHash(*s.machine()), hash);
    EXPECT_TRUE(s.hasSlot(3) && !s.hasSlot(4));
    EXPECT_TRUE(!s.saveSlot(10) && !s.loadSlot(-1));
}

TEST_CASE("A broken uploaded state is rejected and leaves slot and machine as they were") {
    EmulatorSession s;
    ASSERT_TRUE(s.load(controllerRom()));
    runPictures(s, 10);
    ASSERT_TRUE(s.saveSlot(0));
    const std::string good = *s.slotState(0);
    const uint64_t hash = machineHash(*s.machine());
    EXPECT_TRUE(!s.importSlot(0, "MNSS but not really"));
    EXPECT_TRUE(!s.error().empty());
    EXPECT_TRUE(*s.slotState(0) == good);
    EXPECT_EQ(machineHash(*s.machine()), hash);
    EXPECT_TRUE(s.importSlot(1, good));
}

TEST_CASE("Rewind keeps a state every two seconds and steps back through them") {
    EmulatorSession s;
    ASSERT_TRUE(s.load(controllerRom()));
    std::vector<uint8_t> frameAtCheckpoint;
    uint64_t pictures = 0;
    s.setBetweenPictures([&](EmulatorSession &session) {
        if (++pictures % EmulatorSession::rewindInterval == 0) frameAtCheckpoint.push_back(ram(session, 0x12));
    });
    runPictures(s, 250);
    EXPECT_EQ(s.rewindDepth(), 2u);
    ASSERT_TRUE(s.rewindStep());
    EXPECT_EQ(ram(s, 0x12), frameAtCheckpoint[1]); // Picture 240.
    ASSERT_TRUE(s.rewindStep());
    EXPECT_EQ(ram(s, 0x12), frameAtCheckpoint[0]); // Picture 120, the oldest point stays.
    ASSERT_TRUE(s.rewindStep());
    EXPECT_EQ(ram(s, 0x12), frameAtCheckpoint[0]);
}

TEST_CASE("A keyboard recording plays back to the identical machine, and owns the pads meanwhile") {
    EmulatorSession live;
    ASSERT_TRUE(live.load(controllerRom()));
    runPictures(live, 10);
    ASSERT_TRUE(live.startRecording());
    live.setButtons(0, button::b);
    runPictures(live, 20);
    live.setButtons(0, 0);
    live.setButtons(1, button::start);
    runPictures(live, 10);
    const auto text = live.stopRecording();
    ASSERT_TRUE(text.has_value());
    const uint64_t expected = machineHash(*live.machine());
    EXPECT_TRUE(!live.stopRecording());

    std::istringstream in(*text);
    const Recording recording = parseRecording(in);
    EXPECT_EQ(recording.frames, 30u);
    EmulatorSession replay;
    ASSERT_TRUE(replay.load(controllerRom()));
    runPictures(replay, 3); // Anywhere: the recording starts from its savestate.
    ASSERT_TRUE(replay.play(recording));
    replay.setButtons(0, button::a); // Ignored during playback.
    runPictures(replay, 30);
    EXPECT_EQ(machineHash(*replay.machine()), expected);
    EXPECT_TRUE(replay.playing()); // Ends at the next picture.
    runPictures(replay, 1);
    EXPECT_TRUE(!replay.playing());

    Recording other = recording;
    other.romCrc ^= 1;
    EXPECT_TRUE(!replay.play(other));
}

TEST_SUIT_END
