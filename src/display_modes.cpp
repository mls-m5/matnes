#include "display_modes.h"

#include <algorithm>
#include <charconv>

namespace matnes::display {
namespace {
bool sixty(const Mode &mode) { return mode.refresh >= 59 && mode.refresh <= 61; }
bool upTo1080(const Mode &mode) { return mode.height <= 1080 && mode.width <= 1920; }
long area(const Mode &mode) { return static_cast<long>(mode.width) * mode.height; }

std::optional<Mode> largest(const std::vector<Mode> &modes, bool (*accept)(const Mode &)) {
    std::optional<Mode> best;
    for (const auto &mode : modes) {
        if (!accept(mode)) continue;
        if (!best || area(mode) > area(*best) || (area(mode) == area(*best) && mode.refresh > best->refresh)) best = mode;
    }
    return best;
}
} // namespace

std::string name(const Mode &mode) {
    return std::to_string(mode.width) + "x" + std::to_string(mode.height) + "@" + std::to_string(mode.refresh);
}

std::optional<Mode> parse(std::string_view text) {
    Mode mode;
    const auto x = text.find('x'), at = text.find('@');
    if (x == std::string_view::npos || at == std::string_view::npos || at < x) return std::nullopt;
    const auto number = [&](std::string_view part, int &out) {
        const auto result = std::from_chars(part.data(), part.data() + part.size(), out);
        return result.ec == std::errc() && result.ptr == part.data() + part.size() && out > 0;
    };
    if (!number(text.substr(0, x), mode.width) || !number(text.substr(x + 1, at - x - 1), mode.height) ||
        !number(text.substr(at + 1), mode.refresh)) {
        return std::nullopt;
    }
    return mode;
}

std::optional<Mode> autoMode(const std::vector<Mode> &available, const Mode &desktop) {
    if (desktop.refresh >= 50 && upTo1080(desktop)) return std::nullopt;
    if (auto best = largest(available, [](const Mode &m) { return upTo1080(m) && sixty(m); })) return best;
    if (auto best = largest(available, [](const Mode &m) { return upTo1080(m) && m.refresh >= 50; })) return best;
    std::optional<Mode> smallest;
    for (const auto &mode : available) {
        if (sixty(mode) && (!smallest || area(mode) < area(*smallest))) smallest = mode;
    }
    if (smallest) return smallest;
    return std::nullopt;
}

std::vector<std::string> choices(const std::vector<Mode> &available) {
    std::vector<std::string> out{"auto", "desktop"};
    for (const auto &mode : available) {
        const std::string text = name(mode);
        if (std::find(out.begin(), out.end(), text) == out.end()) out.push_back(text);
    }
    return out;
}

} // namespace matnes::display
