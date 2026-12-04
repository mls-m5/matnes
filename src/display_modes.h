#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Fullscreen display modes (native frontend, kmsdrm on a Pi). Platform
// neutral: the frontend lists SDL's modes and applies the choice.
namespace matnes::display {

struct Mode {
    int width = 0;
    int height = 0;
    int refresh = 0; // Hz, 0 = unknown.
    bool operator==(const Mode &) const = default;
};

std::string name(const Mode &mode);                     // "1920x1080@60"
std::optional<Mode> parse(std::string_view text);       // "1920x1080@60"

// What "auto" picks: nothing (keep the desktop mode) when the desktop already
// runs at 50 Hz or more at 1080p or lower; otherwise the largest mode at
// 1080p or lower with 59-61 Hz, then with 50 Hz or more, then the smallest
// mode anywhere with 59-61 Hz. Never keeps 4K@30 when a 50/60 Hz mode exists.
std::optional<Mode> autoMode(const std::vector<Mode> &available, const Mode &desktop);

// The menu's list: "auto", "desktop", then each distinct mode as listed.
std::vector<std::string> choices(const std::vector<Mode> &available);

} // namespace matnes::display
