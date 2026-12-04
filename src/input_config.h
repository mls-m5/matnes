#pragma once

#include <array>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>

// Button bindings for the native frontend (keyboard and joysticks, two
// players). Platform neutral: keys are SDL keycodes as plain integers, so
// this file needs no SDL and can be unit tested. Saved as small text lines
// ("p1.key.a 120", "p2.pad.start button:7") in the config directory.
namespace matnes::input {

inline constexpr std::array<const char *, 8> buttonNames = {"a", "b", "select", "start", "up", "down", "left", "right"};
inline constexpr std::array<const char *, 8> buttonLabels = {"A", "B", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT"};

// One physical joystick input: a button, a hat direction or an axis half.
struct PadInput {
    enum class Kind : uint8_t { None, Button, Hat, AxisPlus, AxisMinus };
    Kind kind = Kind::None;
    uint8_t index = 0;  // Button, hat or axis number.
    uint8_t value = 0;  // Hat direction bits (SDL_HAT_UP=1, RIGHT=2, DOWN=4, LEFT=8).
    bool operator==(const PadInput &) const = default;
};
std::string formatPadInput(const PadInput &input);           // "button:3", "hat:0:1", "axis+:1", "none"
std::optional<PadInput> parsePadInput(std::string_view text);

struct PlayerBindings {
    std::array<int32_t, 8> keys{};      // SDL keycode per NES button (0 = unbound), button::* bit order.
    std::array<int32_t, 8> altKeys{};   // A second key per button (e.g. arrows next to WASD).
    std::array<PadInput, 8> pad{};      // Raw joystick inputs (for controllers SDL does not know).
    // Known game controllers use SDL's standard layout unless the player has
    // rebound the controller in the menu; then `pad` applies to every device.
    bool padCustom = false;
};

struct Bindings {
    std::array<PlayerBindings, 2> players{};
    bool operator==(const Bindings &) const;
};

// Defaults, laid out like a controller: player 1 W/A/S/D (arrows as
// alternatives), K = A, J = B, Backspace or Right Shift = Select, Enter = Start;
// player 2 on the keypad: 8/2/4/6, 3 = A, 1 = B, minus = Select, keypad
// Enter = Start. No default touches a reserved shortcut (isReservedKey).
// Raw joysticks: buttons 1/0 = A/B, 6/7 = Select/Start, hat 0 for the D-pad.
Bindings defaults();
std::string format(const Bindings &bindings);
// Unknown or malformed lines are skipped (a newer file still loads).
Bindings parse(std::istream &input);

// Frontend shortcuts that a NES button must never take: Escape (menu), P
// (pause), R (reset), M (mode), F (fullscreen), L (sprite limit), Tab
// (rewind), 0-9 (slots) and F1-F12.
bool isReservedKey(int32_t key);

// Which NES button (0..7) a key or joystick input is bound to for a player.
std::optional<unsigned> buttonForKey(const PlayerBindings &player, int32_t key);
} // namespace matnes::input
