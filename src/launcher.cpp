#include "launcher.h"

#include "rom_file.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>

namespace matnes::launcher {
namespace {
bool isRom(const std::filesystem::directory_entry &entry) {
    std::error_code error;
    return entry.is_regular_file(error) && romfile::isRomName(entry.path().filename().string());
}

// A .nes file as it is; a zip as itself when it holds one .nes, or one
// ARCHIVE.zip/ENTRY.nes row per .nes inside. Unreadable zips are left out.
void addRom(std::set<std::filesystem::path> &found, const std::filesystem::path &path) {
    std::string extension = path.extension().string();
    for (char &c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (extension != ".zip") {
        found.insert(path);
        return;
    }
    try {
        std::error_code error;
        if (std::filesystem::file_size(path, error) > romfile::maxArchiveSize || error) return;
        std::ifstream file(path, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(file), {}};
        const auto entries = romfile::nesEntries(bytes);
        if (entries.size() == 1) found.insert(path);
        else for (const auto &entry : entries) found.insert(path / entry);
    } catch (const std::exception &) {
        // Not a usable zip: not listed.
    }
}

std::string upper(std::string text) {
    for (char &c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

constexpr std::size_t visibleRows = 14;
} // namespace

std::vector<std::filesystem::path> findRoms(const std::vector<std::filesystem::path> &directories) {
    std::set<std::filesystem::path> found;
    for (const auto &directory : directories) {
        std::error_code error;
        for (const auto &entry : std::filesystem::directory_iterator(directory, error)) {
            if (isRom(entry)) {
                addRom(found, entry.path());
            } else if (entry.is_directory(error)) {
                // One level down: a USB stick's top-level folders.
                for (const auto &inner : std::filesystem::directory_iterator(entry.path(), error)) {
                    if (isRom(inner)) addRom(found, inner.path());
                }
            }
        }
    }
    std::vector<std::filesystem::path> roms(found.begin(), found.end());
    std::sort(roms.begin(), roms.end(), [](const auto &a, const auto &b) {
        return upper(a.filename().string()) < upper(b.filename().string());
    });
    return roms;
}

std::vector<std::filesystem::path> defaultDirectories(const std::filesystem::path &bundled) {
    std::vector<std::filesystem::path> out;
    if (const char *profile = std::getenv("USERPROFILE")) out.push_back(std::filesystem::path(profile) / "roms");
    if (const char *home = std::getenv("HOME")) {
        out.push_back(std::filesystem::path(home) / "roms");
        out.push_back(std::filesystem::path(home) / "ROMs");
    }
    if (const char *user = std::getenv("USER")) out.push_back(std::filesystem::path("/media") / user);
    out.push_back("/mnt");
    if (!bundled.empty()) out.push_back(bundled);
    return out;
}

Launcher::Launcher(std::vector<std::filesystem::path> directories, bool allowQuit)
    : _directories(std::move(directories)), _allowQuit(allowQuit) {
    rescan();
}

void Launcher::rescan() {
    _roms = findRoms(_directories);
    _cursor = std::min(_cursor, count() - 1);
    _confirm = false;
}

namespace {
struct BoardChoice {
    const char *row;
    BoardType board;
    Region region;
};
constexpr BoardChoice boardChoiceRows[] = {
    {"FME-7, NTSC (60 HZ)", BoardType::Fme7, Region::Ntsc},
    {"FME-7, PAL (50 HZ)", BoardType::Fme7, Region::Pal},
    {"SUNSOFT 5B, NTSC (60 HZ)", BoardType::Sunsoft5b, Region::Ntsc},
    {"SUNSOFT 5B, PAL (50 HZ)", BoardType::Sunsoft5b, Region::Pal},
};
} // namespace

void Launcher::askBoard(const std::filesystem::path &rom) {
    _listCursor = _cursor;
    _boardFor = rom;
    _cursor = 0;
    _confirm = false;
}

std::vector<std::string> Launcher::rows() const {
    std::vector<std::string> out;
    if (_boardFor) {
        for (const auto &choice : boardChoiceRows) out.emplace_back(choice.row);
        out.emplace_back("CANCEL");
        return out;
    }
    for (const auto &rom : _roms) out.push_back(upper(rom.stem().string()));
    out.push_back("RESCAN (USB STICK)");
    out.push_back(_confirm ? "PRESS A AGAIN TO SHUT DOWN" : "SHUT DOWN");
    if (_allowQuit) out.push_back("QUIT TO DESKTOP");
    return out;
}

Command Launcher::handle(menu::MenuInput input) {
    using MI = menu::MenuInput;
    if (_boardFor) {
        const std::size_t total = count();
        const auto leave = [&] {
            _boardFor.reset();
            _cursor = _listCursor;
        };
        switch (input) {
        case MI::Up: _cursor = (_cursor + total - 1) % total; return {};
        case MI::Down: _cursor = (_cursor + 1) % total; return {};
        case MI::Back: leave(); return {};
        case MI::Select: break;
        default: return {};
        }
        if (_cursor >= boardChoices) {
            leave();
            return {};
        }
        Command command{Action::Start, *_boardFor, ExplicitProfile{boardChoiceRows[_cursor].board,
                                                                   boardChoiceRows[_cursor].region, std::nullopt,
                                                                   std::nullopt}};
        leave();
        return command;
    }
    const std::size_t total = count();
    const std::size_t shutdownRow = _roms.size() + 1;
    if (input != MI::Select) _confirm = false;
    switch (input) {
    case MI::Up: _cursor = (_cursor + total - 1) % total; return {};
    case MI::Down: _cursor = (_cursor + 1) % total; return {};
    case MI::Left: _cursor = _cursor >= visibleRows ? _cursor - visibleRows : 0; return {};
    case MI::Right: _cursor = std::min(total - 1, _cursor + visibleRows); return {};
    case MI::Back: return {};
    case MI::Select: break;
    }
    if (_cursor < _roms.size()) return {Action::Start, _roms[_cursor]};
    if (_cursor == _roms.size()) {
        rescan();
        return {Action::Rescan};
    }
    if (_cursor == shutdownRow) {
        if (_confirm) return {Action::Shutdown};
        _confirm = true;
        return {};
    }
    return {Action::Quit};
}

void Launcher::draw(debugview::Image &picture, const std::string &version, const std::string &message) const {
    const ScreenFrames::Pixel frame{252, 188, 60, 255}, text{236, 236, 236, 255}, dim{150, 150, 160, 255};
    const ScreenFrames::Pixel bar{40, 64, 152, 255}, panel{12, 12, 24, 255}, red{255, 80, 80, 255};
    picture.fill(0, 0, picture.width, picture.height, {0, 0, 0, 255});
    picture.fill(8, 8, 240, 224, frame);
    picture.fill(10, 10, 236, 220, panel);
    debugview::drawText(picture, 18, 16, _boardFor ? "UNKNOWN BOARD - CHOOSE ONE" : "MATNES - CHOOSE A GAME", frame);
    const auto all = rows();
    const std::size_t first = _cursor >= visibleRows ? _cursor - visibleRows + 1 : 0;
    int y = 32;
    for (std::size_t i = first; i < all.size() && i < first + visibleRows; ++i) {
        const bool action = _boardFor ? i >= boardChoices : i >= _roms.size();
        if (i == _cursor) picture.fill(14, y - 2, 228, 10, bar);
        const auto colour = i == _cursor ? frame
                                         : (!_boardFor && _confirm && i == _roms.size() + 1 ? red : (action ? dim : text));
        // Long names end in "..." instead of being cut at the border.
        const std::string name = all[i].size() > 34 ? all[i].substr(0, 31) + "..." : all[i];
        debugview::drawText(picture, 20, y, (i == _cursor ? "> " : "  ") + name, colour);
        y += 10;
    }
    if (_boardFor) {
        // FME-7 and Sunsoft 5B share mapper 69; the file does not say which, nor the region.
        std::string name = _boardFor->filename().string();
        for (char &c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        debugview::drawText(picture, 18, 160, name.size() > 37 ? name.substr(0, 34) + "..." : name, text);
        debugview::drawText(picture, 18, 170, "IS NOT A KNOWN DUMP. THE CHOICE IS", dim);
        debugview::drawText(picture, 18, 180, "REMEMBERED FOR THIS GAME.", dim);
    } else if (_roms.empty()) {
        debugview::drawText(picture, 18, 180, "NO GAMES (.NES, .ZIP) IN ~/ROMS OR USB", red);
    }
    if (!message.empty()) debugview::drawText(picture, 18, 194, message.substr(0, 37), frame);
    debugview::drawText(picture, 18, 206, "D-PAD MOVE, A START, SELECT+START MENU", dim);
    debugview::drawText(picture, 18, 220, "VERSION " + version, dim);
}
} // namespace matnes::launcher
