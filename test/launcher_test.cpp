#include "board_profile.h"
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

// A stored (uncompressed) zip of the given entries.
std::string storedZip(const std::vector<std::pair<std::string, std::string>> &items) {
    const auto le16 = [](std::string &out, unsigned v) { out += static_cast<char>(v); out += static_cast<char>(v >> 8); };
    const auto le32 = [&](std::string &out, uint32_t v) { le16(out, v & 0xffff); le16(out, v >> 16); };
    std::string file, central;
    for (const auto &[name, data] : items) {
        const auto offset = static_cast<uint32_t>(file.size());
        const uint32_t crc = matnes::crc32(data), size = static_cast<uint32_t>(data.size());
        le32(file, 0x04034b50); le16(file, 20); le16(file, 0); le16(file, 0); le32(file, 0);
        le32(file, crc); le32(file, size); le32(file, size); le16(file, static_cast<unsigned>(name.size())); le16(file, 0);
        file += name + data;
        le32(central, 0x02014b50); le16(central, 20); le16(central, 20); le16(central, 0); le16(central, 0); le32(central, 0);
        le32(central, crc); le32(central, size); le32(central, size); le16(central, static_cast<unsigned>(name.size()));
        le16(central, 0); le16(central, 0); le16(central, 0); le16(central, 0); le32(central, 0); le32(central, offset);
        central += name;
    }
    const auto at = static_cast<uint32_t>(file.size());
    file += central;
    le32(file, 0x06054b50); le32(file, 0); le16(file, static_cast<unsigned>(items.size()));
    le16(file, static_cast<unsigned>(items.size())); le32(file, static_cast<uint32_t>(central.size())); le32(file, at);
    le16(file, 0);
    return file;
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

TEST_CASE("Zips are listed: one row for a single .nes, one per entry for several, bad zips left out") {
    const auto root = std::filesystem::temp_directory_path() / ("matnes-launcher-zip-" + std::to_string(::getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    std::ofstream(root / "Single.zip", std::ios::binary) << storedZip({{"readme.txt", "hi"}, {"Single (E).nes", "x"}});
    std::ofstream(root / "Pack.ZIP", std::ios::binary) << storedZip({{"b.nes", "x"}, {"a.nes", "y"}});
    std::ofstream(root / "Broken.zip", std::ios::binary) << "PK not really";
    std::ofstream(root / "Docs.zip", std::ios::binary) << storedZip({{"manual.txt", "x"}});
    const auto roms = findRoms({root});
    ASSERT_TRUE(roms.size() == 3u);
    EXPECT_EQ(roms[0].lexically_relative(root).generic_string(), "Pack.ZIP/a.nes");
    EXPECT_EQ(roms[1].lexically_relative(root).generic_string(), "Pack.ZIP/b.nes");
    EXPECT_EQ(roms[2].lexically_relative(root).generic_string(), "Single.zip");
    Launcher launcher({root}, false);
    EXPECT_EQ(launcher.rows()[0], "A");
    EXPECT_EQ(launcher.rows()[2], "SINGLE");
    std::filesystem::remove_all(root);
}

TEST_CASE("An unknown mapper 69 dump asks for the board and region, and Back cancels") {
    const auto root = makeTree();
    Launcher launcher({root / "roms"}, false);
    launcher.handle(MI::Down); // zelda-like.nes
    launcher.askBoard(root / "roms" / "zelda-like.nes");
    EXPECT_TRUE(launcher.askingBoard());
    EXPECT_EQ(launcher.rows().size(), 5u);
    EXPECT_EQ(launcher.rows()[0], "FME-7, NTSC (60 HZ)");
    EXPECT_EQ(launcher.rows()[4], "CANCEL");
    launcher.handle(MI::Back);
    EXPECT_TRUE(!launcher.askingBoard());
    EXPECT_EQ(launcher.cursor(), 1u); // Back where the list was.
    launcher.askBoard(root / "roms" / "zelda-like.nes");
    launcher.handle(MI::Down);
    launcher.handle(MI::Down);
    launcher.handle(MI::Down); // SUNSOFT 5B, PAL
    debugview::Image picture(256, 240);
    launcher.draw(picture, "0.1", "");
    const Command command = launcher.handle(MI::Select);
    EXPECT_TRUE(command.action == Action::Start && command.rom.filename() == "zelda-like.nes");
    EXPECT_TRUE(command.profile && command.profile->type == BoardType::Sunsoft5b && command.profile->region == Region::Pal);
    EXPECT_TRUE(!launcher.askingBoard());
    launcher.askBoard(root / "roms" / "zelda-like.nes");
    launcher.handle(MI::Up); // Wraps to CANCEL.
    EXPECT_TRUE(launcher.handle(MI::Select).action == Action::None);
    EXPECT_TRUE(!launcher.askingBoard());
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
