#include "assembler.h"
#include "battery_saver.h"
#include "mapper_mmc1.h"
#include "save_ram.h"
#include "mls-unit-test/unittest.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace {
using namespace matnes;

// MMC1 with 8 KiB work RAM (battery bit as given); INC $6000 at every power-on
// or reset, then a loop. The same idea as save_ram_test's counter.
cartrige::RomData counterRom(bool battery) {
    cartrige::RomData rom;
    rom.header.flags6 = static_cast<uint8_t>(0x10 | (battery ? 0x02 : 0x00));
    rom.header.romSize = 2;
    rom.progRomData.assign(2 * Mmc1Mapper::prgBankSize, 0);
    std::istringstream source(R"(
.org $C000
reset:
    INC $6000
loop:
    JMP loop
.org $FFFA
.word reset, reset, reset
)");
    for (const auto &[address, value] : assembleProgram(source).bytes) {
        rom.progRomData[Mmc1Mapper::prgBankSize + (address - 0xc000)] = static_cast<char>(value);
    }
    return rom;
}

uint8_t firstByte(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    return static_cast<uint8_t>(in.get());
}

bool contains(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }
} // namespace

TEST_SUIT_BEGIN(BatterySaver)

TEST_CASE("The .sav is written when the game changes its RAM, every 10 s, and read back on the next start") {
    const auto root = std::filesystem::temp_directory_path() / ("matnes-battery-" + std::to_string(::getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const auto rom = root / "Counter.zip"; // Side files of a zip: Counter.zip.sav.
    {
        EmulatorSession session;
        BatterySaver saver(session);
        ASSERT_TRUE(session.load(counterRom(true)));
        EXPECT_TRUE(contains(saver.attach(rom, 100.0), "Counter.zip.sav (new)"));
        EXPECT_EQ(saver.flush(), ""); // Nothing written yet: not dirty.
        ASSERT_TRUE(session.stepPicture());
        EXPECT_TRUE(contains(saver.flush(), "written"));
        EXPECT_EQ(firstByte(root / "Counter.zip.sav"), 1);
        EXPECT_EQ(saver.flush(), ""); // Clean again.
        session.reset();
        ASSERT_TRUE(session.stepPicture());
        EXPECT_EQ(saver.tick(105.0), ""); // Dirty, but only 5 s since the last write.
        EXPECT_TRUE(contains(saver.tick(110.5), "written"));
        EXPECT_EQ(firstByte(root / "Counter.zip.sav"), 2);
    }
    {
        EmulatorSession session;
        BatterySaver saver(session);
        ASSERT_TRUE(session.load(counterRom(true)));
        EXPECT_TRUE(contains(saver.attach(rom, 0.0), "loaded"));
        ASSERT_TRUE(session.stepPicture());
        EXPECT_EQ(session.batteryRam()[0], 3); // The counter went on across the "power cycle".
        EXPECT_TRUE(contains(saver.flush(), "written"));
        EXPECT_EQ(firstByte(root / "Counter.zip.sav"), 3);
    }
    std::filesystem::remove_all(root);
}

TEST_CASE("A .sav of the wrong size is neither loaded nor overwritten; boards without a battery have none") {
    const auto root = std::filesystem::temp_directory_path() / ("matnes-battery-size-" + std::to_string(::getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    std::ofstream(root / "Other.sav", std::ios::binary) << std::string(100, '\x7f');
    EmulatorSession session;
    BatterySaver saver(session);
    ASSERT_TRUE(session.load(counterRom(true)));
    EXPECT_TRUE(contains(saver.attach(root / "Other.nes", 0.0), "has 100 bytes, the board 8192; not loaded and not overwritten"));
    EXPECT_TRUE(!saver.path());
    ASSERT_TRUE(session.stepPicture());
    EXPECT_EQ(saver.flush(), "");
    EXPECT_EQ(std::filesystem::file_size(root / "Other.sav"), 100u);

    EmulatorSession plain;
    BatterySaver none(plain);
    ASSERT_TRUE(plain.load(counterRom(false)));
    EXPECT_EQ(none.attach(root / "Plain.nes", 0.0), "");
    ASSERT_TRUE(plain.stepPicture());
    EXPECT_EQ(none.flush(), "");
    EXPECT_TRUE(!std::filesystem::exists(root / "Plain.sav"));
    std::filesystem::remove_all(root);
}

TEST_SUIT_END
