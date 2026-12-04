#include "assembler.h"
#include "emulator_session.h"
#include "machine.h"
#include "mapper_mmc1.h"
#include "save_ram.h"
#include "state_io.h"
#include "mls-unit-test/unittest.h"

#include <filesystem>
#include <memory>
#include <sstream>
#include <vector>

namespace {
using namespace matnes;

// MMC1 board with 8 KiB work RAM; `battery` sets the iNES battery bit. The
// program increments $6000 once per power-on and then loops.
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

void boot(Machine &machine) {
    for (int i = 0; i < 200; ++i) machine.tickCpuCycle();
}
} // namespace

TEST_SUIT_BEGIN(SaveRam)

TEST_CASE("Save file names: Game.nes -> Game.sav, any other name gets .sav appended") {
    EXPECT_TRUE(saveRamPath("dir/Game.nes") == std::filesystem::path("dir/Game.sav"));
    EXPECT_TRUE(saveRamPath("Game.NES") == std::filesystem::path("Game.sav"));
    EXPECT_TRUE(saveRamPath("dir/Game.zip") == std::filesystem::path("dir/Game.zip.sav"));
}

TEST_CASE("Save files round-trip through an atomic write; a missing file is no save") {
    const auto dir = std::filesystem::temp_directory_path() / "matnes_save_ram_test";
    std::filesystem::create_directories(dir);
    const auto path = dir / "a.sav";
    std::filesystem::remove(path);
    EXPECT_TRUE(!readSaveRam(path));
    const std::vector<uint8_t> bytes{1, 2, 3, 0, 255};
    writeSaveRam(path, bytes);
    EXPECT_TRUE(readSaveRam(path) == bytes);
    EXPECT_TRUE(!std::filesystem::exists(dir / "a.sav.tmp"));
    std::filesystem::remove_all(dir);
}

TEST_CASE("Battery boards expose their RAM, track writes and accept only a matching save") {
    Cartridge plain(counterRom(false));
    EXPECT_TRUE(!plain.hasBatteryRam());
    EXPECT_TRUE(plain.batteryRam().empty());
    Cartridge cartridge(counterRom(true));
    ASSERT_TRUE(cartridge.hasBatteryRam());
    EXPECT_EQ(cartridge.batteryRam().size(), 8192u);
    EXPECT_TRUE(!cartridge.batteryRamDirty());
    cartridge.write(0x6001, 0x42);
    EXPECT_TRUE(cartridge.batteryRamDirty());
    cartridge.markBatteryRamSaved();
    EXPECT_TRUE(!cartridge.batteryRamDirty());
    cartridge.write(0x8000, 0x80); // A mapper write is not a RAM write.
    EXPECT_TRUE(!cartridge.batteryRamDirty());
    EXPECT_TRUE(!cartridge.loadBatteryRam(std::vector<uint8_t>(100, 7)));
    EXPECT_EQ(cartridge.batteryRam()[1], 0x42);
    std::vector<uint8_t> save(8192, 0);
    save[1] = 9;
    EXPECT_TRUE(cartridge.loadBatteryRam(save));
    EXPECT_EQ(cartridge.peek(0x6001).value(), 9);
    EXPECT_TRUE(!cartridge.batteryRamDirty());
    StateWriter state; // Loading a savestate may change the RAM: dirty.
    cartridge.saveState(state);
    StateReader reader(state.data());
    cartridge.loadState(reader);
    EXPECT_TRUE(cartridge.batteryRamDirty());
}

TEST_CASE("Integration: the counter survives a power cycle through the save bytes, also via the session") {
    Machine first(std::make_unique<Cartridge>(counterRom(true)), std::make_unique<PpuClockCounter>(),
                  std::make_unique<ApuClockCounter>());
    boot(first);
    EXPECT_EQ(first.cartridge().batteryRam()[0], 1);
    EXPECT_TRUE(first.cartridge().batteryRamDirty());
    const std::vector<uint8_t> save(first.cartridge().batteryRam().begin(), first.cartridge().batteryRam().end());
    Machine second(std::make_unique<Cartridge>(counterRom(true)), std::make_unique<PpuClockCounter>(),
                   std::make_unique<ApuClockCounter>());
    ASSERT_TRUE(second.mutableCartridge().loadBatteryRam(save));
    boot(second);
    EXPECT_EQ(second.cartridge().batteryRam()[0], 2);

    EmulatorSession session;
    ASSERT_TRUE(session.load(counterRom(true)));
    EXPECT_TRUE(session.hasBatteryRam());
    std::vector<uint8_t> five(8192, 0);
    five[0] = 5;
    ASSERT_TRUE(session.loadBatteryRam(five));
    ASSERT_TRUE(session.stepPicture());
    EXPECT_EQ(session.batteryRam()[0], 6); // Reset ran after the load: one increment.
    EXPECT_TRUE(session.batteryRamDirty());
    session.markBatteryRamSaved();
    EXPECT_TRUE(!session.batteryRamDirty());
}

TEST_SUIT_END
