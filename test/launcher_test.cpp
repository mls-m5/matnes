#include "launcher.h"
#include "mls-unit-test/unittest.h"

#include <cstdlib>
#include <fstream>
#include <unistd.h>

namespace {
using namespace matnes;
using namespace matnes::launcher;
using MI = menu::MenuInput;

std::filesystem::path makeTree() {
    const auto root = std::filesystem::temp_directory_path() / ("matnes-launcher-" + std::to_string(::getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "roms");
    std::filesystem::create_directories(root / "usb" / "STICK" / "games");
    for (const auto &path : {root / "roms" / "zelda-like.nes", root / "roms" / "Alpha.NES", root / "roms" / "notes.txt",
                             root / "usb" / "STICK" / "Batman.nes", root / "usb" / "STICK" / "games" / "deep.nes"}) {
        std::ofstream(path) << "x";
    }
    return root;
}
}

TEST_SUIT_BEGIN(Launcher)

TEST_CASE("ROMs are found in folders and one level down on a stick, sorted, any case") {
    const auto root = makeTree();
    const auto roms = findRoms({root / "roms", root / "usb", root / "missing"});
    ASSERT_TRUE(roms.size() == 3u);
    EXPECT_EQ(roms[0].filename().string(), "Alpha.NES");
    EXPECT_EQ(roms[1].filename().string(), "Batman.nes");
    EXPECT_EQ(roms[2].filename().string(), "zelda-like.nes"); // deep.nes is two levels down: not listed.
    std::filesystem::remove_all(root);
}

TEST_CASE("Starting a game, rescanning and a two-step shut down") {
    const auto root = makeTree();
    Launcher launcher({root / "roms"}, false);
    EXPECT_EQ(launcher.rows().size(), 4u); // 2 ROMs, RESCAN, SHUT DOWN.
    const Command start = launcher.handle(MI::Select);
    EXPECT_TRUE(start.action == Action::Start && start.rom.filename() == "Alpha.NES");
    launcher.handle(MI::Up);                  // Wraps to SHUT DOWN.
    EXPECT_EQ(launcher.rows()[launcher.cursor()], "SHUT DOWN");
    EXPECT_TRUE(launcher.handle(MI::Select).action == Action::None);
    EXPECT_TRUE(launcher.confirmingShutdown());
    launcher.handle(MI::Back);                // Anything else cancels.
    EXPECT_TRUE(!launcher.confirmingShutdown());
    launcher.handle(MI::Select);
    EXPECT_TRUE(launcher.handle(MI::Select).action == Action::Shutdown);
    std::ofstream(root / "roms" / "new.nes") << "x";
    launcher.handle(MI::Up);                  // RESCAN.
    EXPECT_TRUE(launcher.handle(MI::Select).action == Action::Rescan);
    EXPECT_EQ(launcher.roms().size(), 3u);
    debugview::Image picture(256, 240);
    launcher.draw(picture, "0.1", "");
    EXPECT_EQ(picture.rgba[(8 * 256 + 8) * 4], 252);
    std::filesystem::remove_all(root);
}

TEST_SUIT_END
