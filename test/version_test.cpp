#include "matnes_version.h"
#include "mls-unit-test/unittest.h"
#include "recording.h"
#include "savestate.h"

#include <regex>
#include <string>

namespace {
using namespace matnes;
cartrige::RomData nrom() {
    cartrige::RomData rom;
    rom.progRomData.assign(cartrige::romUnits, 0);
    rom.progRomData[0] = 0x4c; // JMP $C000
    rom.progRomData[2] = static_cast<char>(0xc0);
    rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
    return rom;
}
}

TEST_SUIT_BEGIN(Version)

TEST_CASE("Version is major.minor.step.hash[-dirty] or the unknown fallback") {
    const std::regex format(R"(^\d+\.\d+\.\d+\.([0-9a-f]{4,40}(-dirty)?|unknown)$)");
    EXPECT_TRUE(std::regex_match(std::string(version), format));
}

TEST_CASE("Savestates and recordings carry the version as information only") {
    Machine machine(nrom());
    const std::string state = saveMachineState(machine);
    const auto info = inspectSavestate(state);
    EXPECT_EQ(info.writer, std::string("matnes ") + version);
    loadMachineState(machine, state); // The INFO section never blocks loading.
    Recording recording;
    EXPECT_TRUE(formatRecording(recording).find(std::string("emulator ") + version) != std::string::npos);
}

TEST_SUIT_END
