#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

namespace matnes {

// Producer and consumer run on the same thread. A frame remains readable until
// the next publish; scanline views are for writing before publish only.
class ScreenFrames {
public:
    static constexpr int width = 256;
    static constexpr int height = 240;
    using Pixel = std::array<std::uint8_t, 4>;
    using Pixels = std::array<Pixel, width * height>;

    std::span<Pixel, width> scanline(std::size_t y);
    void publish();

    const Pixels &completed() const { return _buffers[1 - _working]; }
    // The picture before completed(): still intact in the working buffer
    // between pictures (a frontend reads it right after advance(), for
    // blending on slow displays), overwritten once the next picture renders.
    const Pixels &previous() const { return _buffers[_working]; }
    std::uint64_t number() const { return _number; } // 0 before first publish

    // Savestate restore: rewrite both buffers through `pixel(completed, index)`
    // and set the published-frame count.
    template <typename F> void restore(std::uint64_t number, F &&pixel) {
        for (std::size_t i = 0; i < width * height; ++i) {
            _buffers[_working][i] = pixel(false, i);
            _buffers[1 - _working][i] = pixel(true, i);
        }
        _number = number;
    }

private:
    std::array<Pixels, 2> _buffers{};
    std::size_t _working = 0;
    std::uint64_t _number = 0;
};

// Diagnostic producer, not a PPU clock. Publish once after writing all rows.
class ScreenTestPattern {
public:
    using Clock = std::chrono::steady_clock;

    bool advance(Clock::time_point);
    const ScreenFrames &frames() const { return _frames; }

private:
    ScreenFrames _frames;
    Clock::time_point _next{};
};

} // namespace matnes
