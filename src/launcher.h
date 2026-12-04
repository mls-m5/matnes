#pragma once

#include "board_profile.h"
#include "debug_view.h"
#include "frontend_menu.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// PI4: the console-mode ROM list (Raspberry Pi on a TV). Platform neutral:
// scanning uses std::filesystem, drawing the own pixel font; the frontend
// feeds MenuInput from its controllers and acts on the returned command.
namespace matnes::launcher {

// *.nes and *.zip files (any case) directly in each directory and one level
// below (USB sticks mounted as /media/USER/STICK/...), sorted by name, no
// duplicates. A zip with several .nes files gives one ARCHIVE.zip/ENTRY.nes
// path per entry (rom_file.h reads those).
std::vector<std::filesystem::path> findRoms(const std::vector<std::filesystem::path> &directories);

// Default places: ~/roms, ~/ROMs, /media/<user>/* and /mnt/* (USB sticks),
// %USERPROFILE%\roms on Windows, and `bundled` (the program's own ROMs from a
// release package, share/matnes/roms next to bin/) when given.
std::vector<std::filesystem::path> defaultDirectories(const std::filesystem::path &bundled = {});

enum class Action { None, Start, Rescan, Shutdown, Quit };
struct Command {
    Action action = Action::None;
    std::filesystem::path rom;
    // Set when the player chose the board for an unknown mapper 69 dump.
    std::optional<ExplicitProfile> profile;
};

class Launcher {
public:
    explicit Launcher(std::vector<std::filesystem::path> directories, bool allowQuit = true);
    void rescan();
    const std::vector<std::filesystem::path> &roms() const { return _roms; }
    // Up/Down move, Left/Right page, Select starts or confirms, Back cancels.
    // Shut down needs a second Select ("PRESS A AGAIN TO SHUT DOWN").
    Command handle(menu::MenuInput input);
    // An unknown mapper 69 dump: the rows become FME-7/5B x NTSC/PAL and
    // Cancel; Select starts the ROM with that profile, Back cancels.
    void askBoard(const std::filesystem::path &rom);
    bool askingBoard() const { return _boardFor.has_value(); }
    void draw(debugview::Image &picture, const std::string &version, const std::string &message) const;
    std::size_t cursor() const { return _cursor; }
    std::vector<std::string> rows() const; // ROM names, then the actions.
    bool confirmingShutdown() const { return _confirm; }

private:
    std::size_t count() const { return _boardFor ? boardChoices + 1 : _roms.size() + (_allowQuit ? 3 : 2); }
    static constexpr std::size_t boardChoices = 4;
    std::vector<std::filesystem::path> _directories;
    std::vector<std::filesystem::path> _roms;
    bool _allowQuit;
    std::size_t _cursor = 0;
    bool _confirm = false;
    std::optional<std::filesystem::path> _boardFor;
    std::size_t _listCursor = 0; // Where the list was before askBoard.
};
} // namespace matnes::launcher
