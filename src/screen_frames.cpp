#include "screen_frames.h"

#include <stdexcept>

namespace matnes {

std::span<ScreenFrames::Pixel, ScreenFrames::width> ScreenFrames::scanline(std::size_t y) {
    if (y >= height) throw std::out_of_range("Screen scanline");
    return std::span<Pixel, width>(_buffers[_working].data() + y * width, width);
}

void ScreenFrames::publish() {
    _working = 1 - _working;
    ++_number;
}

bool ScreenTestPattern::advance(Clock::time_point now) {
    constexpr auto period = std::chrono::duration_cast<Clock::duration>(
        std::chrono::nanoseconds{1'000'000'000 / 60});
    if (_frames.number() != 0 && now < _next) return false;

    const int phase = _frames.number() % 16;
    for (int y = 0; y < ScreenFrames::height; ++y) {
        auto line = _frames.scanline(y);
        for (int x = 0; x < ScreenFrames::width; ++x) {
            using Pixel = ScreenFrames::Pixel;
            const int scrolledX = (x + ScreenFrames::width - phase) % ScreenFrames::width;
            Pixel pixel = ((scrolledX / 8 + y / 8) % 2 == 0)
                              ? Pixel{34, 41, 58, 255}
                              : Pixel{58, 68, 90, 255};
            if (y < 32 && x < 32) pixel = {244, 67, 54, 255};
            if (y < 32 && x >= ScreenFrames::width - 32) pixel = {76, 195, 91, 255};
            if (y >= ScreenFrames::height - 32 && x < 32) pixel = {66, 133, 255, 255};
            if (y >= ScreenFrames::height - 32 && x >= ScreenFrames::width - 32) {
                pixel = {255, 219, 59, 255};
            }
            line[x] = pixel;
        }
    }
    _frames.publish(); // Synthetic vblank: the entire frame is now complete.
    _next += period;
    if (_frames.number() == 1 || _next <= now) _next = now + period;
    return true;
}

} // namespace matnes
