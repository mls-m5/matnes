#include "assembler_rom.h"
#include "mls-unit-test/unittest.h"
#include "recording.h"
#include "savestate.h"

#include <sstream>

namespace {
using namespace matnes;

Recording parse(const std::string &text) {
    std::istringstream input(text);
    return parseRecording(input);
}
std::string parseError(const std::string &text) {
    try {
        (void)parse(text);
    } catch (const std::invalid_argument &error) {
        return error.what();
    }
    return "<no error>";
}
cartrige::RomData smallRom() {
    std::istringstream source(".org $C000\nreset: JMP reset\n.org $FFFA\n.word reset, reset, reset\n");
    return assembleNrom(source);
}
const std::string header = "MATNES-RECORDING 1\nrom-crc 0000ABCD\nregion pal\nemulator test\nstart cold\nframes 100\n";
} // namespace

TEST_SUIT_BEGIN(Recording)

TEST_CASE("Recordings format and parse back with only the changes") {
    InputRecorder recorder;
    for (uint64_t frame = 0; frame < 50; ++frame) {
        std::array<uint8_t, 2> pads{};
        if (frame >= 10 && frame < 20) pads[0] = 0x81;
        if (frame >= 15 && frame < 16) pads[1] = 0x08;
        recorder.frame(frame, pads);
    }
    EXPECT_TRUE(recorder.changes() == (std::vector<InputChange>{{10, {0x81, 0}}, {15, {0x81, 0x08}}, {16, {0x81, 0}},
                                                                 {20, {0, 0}}}));
    Recording recording;
    recording.romCrc = 0x03ec46af;
    recording.region = Region::Pal;
    recording.frames = 50;
    recording.changes = recorder.changes();
    const auto text = formatRecording(recording);
    EXPECT_EQ(text, std::string("MATNES-RECORDING 1\nrom-crc 03EC46AF\nregion pal\nemulator ") + version + "\nstart cold\n"
                                "frames 50\n# frame pad1 pad2\n10 81 00\n15 81 08\n16 81 00\n20 00 00\n");
    const auto back = parse(text);
    EXPECT_EQ(back.romCrc, 0x03ec46afu);
    EXPECT_TRUE(back.region == Region::Pal);
    EXPECT_EQ(back.frames, 50u);
    EXPECT_TRUE(back.changes == recording.changes);
    EXPECT_TRUE(!back.startState);
    EXPECT_TRUE(back.padsAt(9) == (std::array<uint8_t, 2>{0, 0}));
    EXPECT_TRUE(back.padsAt(10) == (std::array<uint8_t, 2>{0x81, 0}));
    EXPECT_TRUE(back.padsAt(15) == (std::array<uint8_t, 2>{0x81, 0x08}));
    EXPECT_TRUE(back.padsAt(49) == (std::array<uint8_t, 2>{0, 0}));
}

TEST_CASE("Embedded savestates use base64 and survive a round trip") {
    for (const std::string bytes : {std::string(), std::string("a"), std::string("ab"), std::string("abc"),
                                    std::string("\0\xff\x10\x80", 4)}) {
        EXPECT_EQ(base64Decode(base64Encode(bytes)), bytes);
    }
    EXPECT_EQ(base64Encode("Man"), std::string("TWFu"));
    EXPECT_EQ(base64Encode("Ma"), std::string("TWE="));
    EXPECT_THROW(base64Decode("TWF"), std::invalid_argument);
    EXPECT_THROW(base64Decode("TW=u"), std::invalid_argument);
    EXPECT_THROW(base64Decode("TW!u"), std::invalid_argument);

    Machine machine(smallRom());
    for (int i = 0; i < 1000; ++i) machine.tickCpuCycle();
    Recording recording;
    recording.romCrc = prgChrCrc32(machine.cartridge().rom());
    recording.startState = saveMachineState(machine);
    recording.frames = 5;
    const auto back = parse(formatRecording(recording));
    EXPECT_TRUE(back.startState == recording.startState);
    Machine fresh(smallRom());
    prepareMachineForRecording(fresh, back);
    EXPECT_TRUE(saveMachineState(fresh) == *recording.startState);
}

TEST_CASE("Recordings for another ROM or region are refused") {
    Machine machine(smallRom());
    Recording recording;
    recording.romCrc = prgChrCrc32(machine.cartridge().rom()) ^ 1u;
    EXPECT_THROW(prepareMachineForRecording(machine, recording), std::invalid_argument);
    recording.romCrc ^= 1u;
    recording.region = Region::Pal;
    EXPECT_THROW(prepareMachineForRecording(machine, recording), std::invalid_argument);
    recording.region = Region::Ntsc;
    prepareMachineForRecording(machine, recording); // Cold start: nothing to load.
}

TEST_CASE("Malformed recordings name the line") {
    EXPECT_TRUE(parseError("hello\n").find("line 1: not a matnes recording") != std::string::npos);
    EXPECT_TRUE(parseError(header + "5 01 00\n5 02 00\n").find("line 8: frames must increase") != std::string::npos);
    EXPECT_TRUE(parseError(header + "5 1FF 00\n").find("line 7: bad pad mask") != std::string::npos);
    EXPECT_TRUE(parseError(header + "100 01 00\n").find("after the recorded length") != std::string::npos);
    EXPECT_TRUE(parseError(header + "5 01\n").find("expected 'frame pad1 pad2'") != std::string::npos);
    EXPECT_TRUE(parseError("MATNES-RECORDING 1\nrom-crc XYZ\n").find("line 2: bad ROM CRC") != std::string::npos);
    EXPECT_TRUE(parseError("MATNES-RECORDING 1\nrom-crc 1\nregion secam\n").find("region") != std::string::npos);
    EXPECT_TRUE(parseError("MATNES-RECORDING 1\nrom-crc 1\nregion ntsc\nemulator x\nstart warm\n").find("start must") !=
                std::string::npos);
    const auto withComments = parse(header + "\n# comment\r\n7 02 00\r\n");
    EXPECT_EQ(withComments.changes.size(), 1u);
}

TEST_SUIT_END
