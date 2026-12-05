#pragma once

#include "debug_view.h"
#include "input_config.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// Native pause menu / settings overlay: drawn into a 256x240 picture with the
// project's own pixel font, on top of the dimmed game picture. Platform
// neutral (no SDL): the frontend turns its events into MenuInput and acts on
// the returned commands. Frontend only; the core and replays never see it.
namespace matnes::menu {

enum class MenuInput { Up, Down, Left, Right, Select, Back };

enum class CommandKind {
    None, Resume, Quit, CycleMode, ToggleFullscreen, ToggleScale, ToggleSpriteLimit, CycleRunAhead, ToggleAudioLatency,
    CycleDisplayMode, // `step` +1/-1 through the fullscreen display modes (auto, desktop, WxH@Hz).
    CycleBlend,       // `step` +1/-1 through auto, on, off.
    CyclePixels,      // `step` +1/-1 through sharp, rounded, smooth.
    CycleAudioOutput, // `step` +1/-1 through the playback devices.
    SaveSlot, LoadSlot, ResetGame,
    StartCapture,   // The frontend should capture the next key or joystick input.
    BindingsChanged // `bindings` was edited (reset to defaults); save it.
};
struct Command {
    CommandKind kind = CommandKind::None;
    unsigned player = 0;  // StartCapture
    bool keyboard = true; // StartCapture: keyboard key or joystick input
    unsigned button = 0;  // StartCapture: NES button 0..7
    int step = 1;         // CycleDisplayMode, CycleBlend, CyclePixels, CycleAudioOutput: direction.
};

// What the menu shows besides its own state (all owned by the frontend).
struct Status {
    std::string version;
    std::string mode;      // e.g. "60 HZ NTSC", "PAL LOCKED"
    int slot = 1;
    bool slotUsed = false;
    bool fullscreen = false;
    bool integerScale = true;
    std::string displayMode = "auto"; // e.g. "AUTO (1920X1080@60)"
    std::string blend = "auto";       // e.g. "AUTO (ON: 2 PER REFRESH)"
    std::string pixels = "sharp";     // sharp, rounded, smooth
    bool spriteLimit = false; // true = hardware 8 per line.
    int runAhead = 0;
    bool lowLatencyAudio = false;
    std::string audioOutput = "system default"; // e.g. "HDMI 0 (BY POWER)".
    double latencyMs = 0;     // Measured input poll to finished swap.
    bool console = false;     // PI4 console mode: QUIT goes back to the ROM list.
    std::string message;   // One line of feedback ("SAVED IN SLOT 3").
    std::string buildType; // Release, Debug, ...
    std::string warning;   // Shown in red, e.g. the emulation cannot keep up.
};

class PauseMenu {
public:
    bool open() const { return _open; }
    void show();
    void hide() { _open = false; _capture.reset(); }
    // Left/Right on the slot line change the slot through this pointer.
    Command handle(MenuInput input, int &slot);

    // Capture of a new binding. accept() stores it; a reserved key is refused
    // (returns false and keeps waiting); cancel() leaves the binding as it was.
    bool capturing() const { return _capture.has_value(); }
    bool captureKeyboard() const { return _capture && _capture->keyboard; }
    unsigned capturePlayer() const { return _capture ? _capture->player : 0; }
    bool acceptKey(input::Bindings &bindings, int32_t key);
    void acceptPad(input::Bindings &bindings, const input::PadInput &pad);
    void cancelCapture() { _capture.reset(); }

    // Names for keys (SDL_GetKeyName in the frontend).
    using KeyName = std::function<std::string(int32_t)>;
    void draw(debugview::Image &picture, const Status &status, const input::Bindings &bindings,
              const KeyName &keyName) const;

    // For tests: the labels of the current page, highlighted index.
    std::vector<std::string> lines(const Status &status, const input::Bindings &bindings, const KeyName &keyName) const;
    std::size_t cursor() const { return _cursor; }

private:
    enum class Page { Main, Buttons };
    struct Capture {
        unsigned player;
        bool keyboard;
        unsigned button;
    };
    std::size_t itemCount() const;
    bool _open = false;
    Page _page = Page::Main;
    std::size_t _cursor = 0;
    unsigned _player = 0;     // Buttons page: which player.
    bool _keyboard = true;    // Buttons page: keyboard or controller.
    std::optional<Capture> _capture;
};
} // namespace matnes::menu
