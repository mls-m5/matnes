#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace matnes {
// Optional pixel smoothing for the presented picture (presentation only;
// emulation, hashes and snapshots of the emulated picture are unchanged).
// Each new emulated picture is scaled once, on the CPU, to a fixed 2x size;
// the renderer then draws that like the plain picture, so the cost does not
// grow with the display resolution.
enum class PixelMode {
    Sharp,   // The picture as it is (default).
    Rounded, // MMPX 2x: rounded diagonals, palette-exact (no new colours).
    Smooth,  // 2xBR 2x: edge-directed with blended corners, drawn with linear filtering.
};
const char *pixelModeName(PixelMode mode); // sharp, rounded, smooth
std::optional<PixelMode> parsePixelMode(std::string_view text);

// Pixels are 32-bit RGBA words as stored by ScreenFrames (R in the lowest
// byte on little-endian machines; the rules only need equality and channel
// sums, so byte order does not change which pixels are chosen except for the
// colour distance weights of smooth). dst holds (2 * width) x (2 * height).
void mmpx2x(std::span<const uint32_t> src, int width, int height, std::span<uint32_t> dst);
void xbr2x(std::span<const uint32_t> src, int width, int height, std::span<uint32_t> dst);
void scale2x(PixelMode mode, std::span<const uint32_t> src, int width, int height, std::span<uint32_t> dst);
} // namespace matnes
