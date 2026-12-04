#include "input_config.h"

#include <charconv>
#include <istream>
#include <sstream>

namespace matnes::input {
namespace {
// SDL keycodes are the ASCII value for printable keys; the others carry
// bit 30 (SDLK_SCANCODE_MASK) plus the scancode. Values from SDL_keycode.h.
constexpr int32_t scancode(int32_t code) { return code | (1 << 30); }
constexpr int32_t keyRight = scancode(79), keyLeft = scancode(80), keyDown = scancode(81), keyUp = scancode(82);
constexpr int32_t keyReturn = '\r', keyRightShift = scancode(229), keyBackspace = '\b';
constexpr int32_t keypad(int n) { return scancode(n == 0 ? 98 : 88 + n); } // SDLK_KP_1 = scancode 89.
constexpr int32_t keypadMinus = scancode(86), keypadEnter = scancode(88);

std::optional<unsigned> number(std::string_view text) {
    unsigned value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value > 255) return std::nullopt;
    return value;
}
} // namespace

std::string formatPadInput(const PadInput &input) {
    switch (input.kind) {
    case PadInput::Kind::Button: return "button:" + std::to_string(input.index);
    case PadInput::Kind::Hat: return "hat:" + std::to_string(input.index) + ":" + std::to_string(input.value);
    case PadInput::Kind::AxisPlus: return "axis+:" + std::to_string(input.index);
    case PadInput::Kind::AxisMinus: return "axis-:" + std::to_string(input.index);
    default: return "none";
    }
}

std::optional<PadInput> parsePadInput(std::string_view text) {
    if (text == "none") return PadInput{};
    const auto colon = text.find(':');
    if (colon == std::string_view::npos) return std::nullopt;
    const std::string_view kind = text.substr(0, colon), rest = text.substr(colon + 1);
    PadInput input;
    if (kind == "hat") {
        const auto second = rest.find(':');
        if (second == std::string_view::npos) return std::nullopt;
        const auto index = number(rest.substr(0, second)), value = number(rest.substr(second + 1));
        if (!index || !value) return std::nullopt;
        return PadInput{PadInput::Kind::Hat, static_cast<uint8_t>(*index), static_cast<uint8_t>(*value)};
    }
    const auto index = number(rest);
    if (!index) return std::nullopt;
    input.index = static_cast<uint8_t>(*index);
    if (kind == "button") input.kind = PadInput::Kind::Button;
    else if (kind == "axis+") input.kind = PadInput::Kind::AxisPlus;
    else if (kind == "axis-") input.kind = PadInput::Kind::AxisMinus;
    else return std::nullopt;
    return input;
}

bool Bindings::operator==(const Bindings &other) const {
    for (std::size_t p = 0; p < 2; ++p) {
        if (players[p].keys != other.players[p].keys || players[p].altKeys != other.players[p].altKeys ||
            players[p].pad != other.players[p].pad ||
            players[p].padCustom != other.players[p].padCustom) {
            return false;
        }
    }
    return true;
}

Bindings defaults() {
    Bindings b;
    b.players[0].keys = {'k', 'j', keyBackspace, keyReturn, 'w', 's', 'a', 'd'};
    b.players[0].altKeys = {0, 0, keyRightShift, 0, keyUp, keyDown, keyLeft, keyRight};
    b.players[1].keys = {keypad(3), keypad(1), keypadMinus, keypadEnter, keypad(8), keypad(2), keypad(4), keypad(6)};
    using K = PadInput::Kind;
    for (auto &player : b.players) {
        player.pad = {PadInput{K::Button, 1, 0}, PadInput{K::Button, 0, 0}, PadInput{K::Button, 6, 0},
                      PadInput{K::Button, 7, 0}, PadInput{K::Hat, 0, 1},    PadInput{K::Hat, 0, 4},
                      PadInput{K::Hat, 0, 8},    PadInput{K::Hat, 0, 2}};
    }
    return b;
}

std::string format(const Bindings &bindings) {
    std::ostringstream out;
    out << "# matnes button bindings: pN.key.BUTTON <SDL keycode>, pN.pad.BUTTON <raw joystick input>\n";
    for (std::size_t p = 0; p < 2; ++p) {
        for (std::size_t i = 0; i < 8; ++i) {
            out << 'p' << p + 1 << ".key." << buttonNames[i] << ' ' << bindings.players[p].keys[i] << '\n';
        }
        for (std::size_t i = 0; i < 8; ++i) {
            out << 'p' << p + 1 << ".alt." << buttonNames[i] << ' ' << bindings.players[p].altKeys[i] << '\n';
        }
        for (std::size_t i = 0; i < 8; ++i) {
            out << 'p' << p + 1 << ".pad." << buttonNames[i] << ' ' << formatPadInput(bindings.players[p].pad[i]) << '\n';
        }
        out << 'p' << p + 1 << ".pad-custom " << (bindings.players[p].padCustom ? 1 : 0) << '\n';
    }
    return out.str();
}

Bindings parse(std::istream &input) {
    Bindings b = defaults();
    for (std::string line; std::getline(input, line);) {
        std::istringstream in(line);
        std::string key, value;
        if (!(in >> key >> value) || key.size() < 8 || key[0] != 'p' || (key[1] != '1' && key[1] != '2')) continue;
        const std::size_t player = static_cast<std::size_t>(key[1] - '1');
        if (key.compare(2, std::string::npos, ".pad-custom") == 0) {
            b.players[player].padCustom = value == "1";
            continue;
        }
        const bool isKey = key.compare(2, 5, ".key.") == 0, isAlt = key.compare(2, 5, ".alt.") == 0;
        const bool isPad = key.compare(2, 5, ".pad.") == 0;
        const std::string name = key.substr(7);
        for (std::size_t i = 0; i < 8; ++i) {
            if (name != buttonNames[i]) continue;
            if (isKey || isAlt) {
                try {
                    (isKey ? b.players[player].keys : b.players[player].altKeys)[i] = static_cast<int32_t>(std::stol(value));
                } catch (const std::exception &) {
                }
            } else if (isPad) {
                if (const auto pad = parsePadInput(value)) b.players[player].pad[i] = *pad;
            }
        }
    }
    return b;
}

bool isReservedKey(int32_t key) {
    if (key == 27 || key == '\t' || key == 'p' || key == 'r' || key == 'm' || key == 'f' || key == 'l') return true;
    if (key >= '0' && key <= '9') return true;
    return key >= scancode(58) && key <= scancode(69); // SDLK_F1 .. SDLK_F12.
}

std::optional<unsigned> buttonForKey(const PlayerBindings &player, int32_t key) {
    if (key == 0) return std::nullopt;
    for (unsigned i = 0; i < 8; ++i) {
        if (player.keys[i] == key || player.altKeys[i] == key) return i;
    }
    return std::nullopt;
}
} // namespace matnes::input
