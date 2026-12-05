#include "frontend_menu.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace matnes::menu {
namespace {
// Main page rows.
enum MainRow : std::size_t {
    Continue, Mode, Slot, Save, Load, Buttons1, Buttons2, Fullscreen, Scale, Display, Blend, Pixels, Sprites, RunAhead,
    AudioLatency, AudioOutput, Reset, Quit, MainCount
};
constexpr std::size_t visibleRows = 14; // Longer pages scroll with the cursor.
// Buttons page rows: device, 8 NES buttons, restore defaults, back.
constexpr std::size_t deviceRow = 0, firstButtonRow = 1, defaultsRow = 9, backRow = 10, buttonsCount = 11;

std::string upper(std::string text) {
    for (char &c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

std::string padName(const input::PadInput &pad) {
    using K = input::PadInput::Kind;
    switch (pad.kind) {
    case K::Button: return "BUTTON " + std::to_string(pad.index);
    case K::Hat: {
        const char *direction = pad.value == 1 ? "UP" : pad.value == 2 ? "RIGHT" : pad.value == 4 ? "DOWN" : "LEFT";
        return "HAT " + std::to_string(pad.index) + " " + direction;
    }
    case K::AxisPlus: return "AXIS " + std::to_string(pad.index) + "+";
    case K::AxisMinus: return "AXIS " + std::to_string(pad.index) + "-";
    default: return "-";
    }
}
} // namespace

void PauseMenu::show() {
    _open = true;
    _page = Page::Main;
    _cursor = 0;
    _capture.reset();
}

std::size_t PauseMenu::itemCount() const { return _page == Page::Main ? MainCount : buttonsCount; }

Command PauseMenu::handle(MenuInput in, int &slot) {
    if (!_open || _capture) return {};
    const std::size_t count = itemCount();
    switch (in) {
    case MenuInput::Up: _cursor = (_cursor + count - 1) % count; return {};
    case MenuInput::Down: _cursor = (_cursor + 1) % count; return {};
    case MenuInput::Back:
        if (_page == Page::Buttons) {
            _page = Page::Main;
            _cursor = _player == 0 ? Buttons1 : Buttons2;
            return {};
        }
        _open = false;
        return {CommandKind::Resume};
    case MenuInput::Left:
    case MenuInput::Right: {
        const int step = in == MenuInput::Right ? 1 : -1;
        if (_page == Page::Main && _cursor == Slot) {
            slot = (slot + 10 + step) % 10;
            return {};
        }
        if (_page == Page::Main && _cursor == Mode) return {CommandKind::CycleMode};
        if (_page == Page::Main && _cursor == Display) return {CommandKind::CycleDisplayMode, 0, true, 0, step};
        if (_page == Page::Main && _cursor == Blend) return {CommandKind::CycleBlend, 0, true, 0, step};
        if (_page == Page::Main && _cursor == Pixels) return {CommandKind::CyclePixels, 0, true, 0, step};
        if (_page == Page::Main && _cursor == AudioOutput) return {CommandKind::CycleAudioOutput, 0, true, 0, step};
        if (_page == Page::Buttons && _cursor == deviceRow) _keyboard = !_keyboard;
        return {};
    }
    case MenuInput::Select: break;
    }
    if (_page == Page::Main) {
        switch (_cursor) {
        case Continue: _open = false; return {CommandKind::Resume};
        case Mode: return {CommandKind::CycleMode};
        case Slot: slot = (slot + 1) % 10; return {};
        case Save: return {CommandKind::SaveSlot};
        case Load: return {CommandKind::LoadSlot};
        case Buttons1:
        case Buttons2:
            _player = _cursor == Buttons1 ? 0 : 1;
            _page = Page::Buttons;
            _cursor = firstButtonRow;
            return {};
        case Fullscreen: return {CommandKind::ToggleFullscreen};
        case Scale: return {CommandKind::ToggleScale};
        case Display: return {CommandKind::CycleDisplayMode, 0, true, 0, 1};
        case Blend: return {CommandKind::CycleBlend, 0, true, 0, 1};
        case Pixels: return {CommandKind::CyclePixels, 0, true, 0, 1};
        case Sprites: return {CommandKind::ToggleSpriteLimit};
        case RunAhead: return {CommandKind::CycleRunAhead};
        case AudioLatency: return {CommandKind::ToggleAudioLatency};
        case AudioOutput: return {CommandKind::CycleAudioOutput, 0, true, 0, 1};
        case Reset: _open = false; return {CommandKind::ResetGame};
        default: return {CommandKind::Quit};
        }
    }
    if (_cursor == deviceRow) {
        _keyboard = !_keyboard;
        return {};
    }
    if (_cursor == backRow) {
        _page = Page::Main;
        _cursor = _player == 0 ? Buttons1 : Buttons2;
        return {};
    }
    if (_cursor == defaultsRow) return {CommandKind::BindingsChanged, _player, _keyboard, 99};
    const auto button = static_cast<unsigned>(_cursor - firstButtonRow);
    _capture = Capture{_player, _keyboard, button};
    return {CommandKind::StartCapture, _player, _keyboard, button};
}

bool PauseMenu::acceptKey(input::Bindings &bindings, int32_t key) {
    if (!_capture || !_capture->keyboard || input::isReservedKey(key)) return false;
    auto &player = bindings.players[_capture->player];
    // A key belongs to one NES button only: clear it elsewhere first.
    for (auto &p : bindings.players) {
        for (std::size_t i = 0; i < 8; ++i) {
            if (p.keys[i] == key) p.keys[i] = 0;
            if (p.altKeys[i] == key) p.altKeys[i] = 0;
        }
    }
    player.keys[_capture->button] = key;
    _capture.reset();
    return true;
}

void PauseMenu::acceptPad(input::Bindings &bindings, const input::PadInput &pad) {
    if (!_capture || _capture->keyboard) return;
    auto &player = bindings.players[_capture->player];
    for (auto &other : player.pad) {
        if (other == pad) other = {};
    }
    player.pad[_capture->button] = pad;
    player.padCustom = true;
    _capture.reset();
}

std::vector<std::string> PauseMenu::lines(const Status &status, const input::Bindings &bindings,
                                          const KeyName &keyName) const {
    std::vector<std::string> out;
    if (_page == Page::Main) {
        out = {"CONTINUE",
               "MODE: " + upper(status.mode),
               "SLOT: " + std::to_string(status.slot) + (status.slotUsed ? " (USED)" : " (EMPTY)"),
               "SAVE STATE",
               "LOAD STATE",
               "BUTTONS PLAYER 1",
               "BUTTONS PLAYER 2",
               std::string("FULLSCREEN: ") + (status.fullscreen ? "ON" : "OFF"),
               std::string("SCALING: ") + (status.integerScale ? "INTEGER" : "FILL"),
               "DISPLAY: " + upper(status.displayMode),
               "BLEND: " + upper(status.blend),
               "PIXELS: " + upper(status.pixels),
               std::string("SPRITES: ") + (status.spriteLimit ? "8 PER LINE (HARDWARE)" : "ALL (NO FLICKER)"),
               "RUN-AHEAD: " + (status.runAhead == 0 ? std::string("OFF") : std::to_string(status.runAhead) + " PICTURE" +
                                                                                  (status.runAhead > 1 ? "S" : "")),
               std::string("AUDIO DELAY: ") + (status.lowLatencyAudio ? "25 MS (LOW)" : "50 MS"),
               "AUDIO OUT: " + upper(status.audioOutput).substr(0, 24),
               "RESET GAME",
               status.console ? "BACK TO ROM LIST" : "QUIT"};
        return out;
    }
    const auto &player = bindings.players[_player];
    out.push_back(std::string("DEVICE: ") + (_keyboard ? "KEYBOARD" : "CONTROLLER"));
    for (std::size_t i = 0; i < 8; ++i) {
        std::string value;
        if (_capture && _capture->button == i && _capture->player == _player && _capture->keyboard == _keyboard) {
            value = _keyboard ? "PRESS A KEY" : "PRESS A BUTTON";
        } else if (_keyboard) {
            value = player.keys[i] ? upper(keyName(player.keys[i])) : "-";
            if (player.altKeys[i]) value += " / " + upper(keyName(player.altKeys[i]));
        } else {
            value = player.padCustom ? padName(player.pad[i]) : "STANDARD";
        }
        std::string label = input::buttonLabels[i];
        label.resize(7, ' ');
        out.push_back(label + value);
    }
    out.push_back("RESTORE DEFAULTS");
    out.push_back("BACK");
    return out;
}

void PauseMenu::draw(debugview::Image &picture, const Status &status, const input::Bindings &bindings,
                     const KeyName &keyName) const {
    // Dim the game picture, then a framed panel in the NES palette's spirit.
    for (std::size_t i = 0; i < picture.rgba.size(); i += 4) {
        for (std::size_t c = 0; c < 3; ++c) picture.rgba[i + c] = static_cast<uint8_t>(picture.rgba[i + c] / 4);
    }
    const ScreenFrames::Pixel frame{252, 188, 60, 255}, text{236, 236, 236, 255}, dim{150, 150, 160, 255};
    const ScreenFrames::Pixel bar{40, 64, 152, 255}, panel{12, 12, 24, 255};
    picture.fill(8, 8, 240, 224, frame);
    picture.fill(10, 10, 236, 220, panel);
    const std::string title = _page == Page::Main ? "MATNES - PAUSED"
                                                  : "BUTTONS PLAYER " + std::to_string(_player + 1);
    debugview::drawText(picture, 18, 16, title, frame);
    const auto rows = lines(status, bindings, keyName);
    int y = 28;
    const std::size_t first = _cursor >= visibleRows ? _cursor - visibleRows + 1 : 0;
    for (std::size_t i = first; i < rows.size() && i < first + visibleRows; ++i) {
        if (i == _cursor) picture.fill(14, y - 2, 228, 10, bar);
        debugview::drawText(picture, 20, y, (i == _cursor ? "> " : "  ") + rows[i], i == _cursor ? frame : text);
        y += 10;
    }
    if (_page == Page::Main) {
        // Notes for the highlighted line; otherwise the measured latency.
        std::string note;
        if (_cursor == Sprites) note = "GAMES HIDING SPRITES NEED IT ON";
        else if (_cursor == Display) note = "FULLSCREEN MODE; AUTO PREFERS 60 HZ";
        else if (_cursor == Blend) note = "MIXES 2 PICTURES ON 30 HZ DISPLAYS";
        else if (_cursor == RunAhead) note = "SHOWS PRESSES EARLIER, COSTS CPU";
        else if (_cursor == AudioOutput) note = "SWITCHES NOW, SAVED ON THIS COMPUTER";
        else if (status.latencyMs > 0) {
            char line[40];
            std::snprintf(line, sizeof line, "INPUT TO SCREEN %.1f MS + TV", status.latencyMs);
            note = line;
        }
        debugview::drawText(picture, 18, 175, note, dim);
    }
    std::string help = _capture ? (_capture->keyboard ? "ESC CANCELS. P R M F TAB 0-9 F1-F12 ARE RESERVED"
                                                      : "ESC CANCELS")
                                : "ARROWS / D-PAD MOVE, ENTER / A SELECT, ESC / B BACK";
    if (!status.warning.empty()) {
        const ScreenFrames::Pixel red{255, 80, 80, 255};
        debugview::drawText(picture, 18, 184, status.warning.substr(0, 37), red);
        if (status.warning.size() > 37) debugview::drawText(picture, 18, 193, status.warning.substr(37, 37), red);
    }
    if (!status.message.empty()) debugview::drawText(picture, 18, 202, status.message, frame);
    debugview::drawText(picture, 18, 211, help.substr(0, 37), dim);
    debugview::drawText(picture, 18, 220,
                        "VERSION " + status.version + (status.buildType.empty() ? "" : " " + upper(status.buildType)), dim);
}
} // namespace matnes::menu
