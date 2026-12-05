#pragma once

#include "pixel_scaler.h"
#include "screen_frames.h"

#include <cstdint>
#include <string>
#include <vector>

namespace matnes {

// Owns GL objects. Construct, draw and destroy with the context current.
// Works on OpenGL ES 2.0 and 3.x contexts alike (and WebGL 1 and 2).
class ScreenRenderer {
public:
    explicit ScreenRenderer(const ScreenFrames &);
    ~ScreenRenderer();
    ScreenRenderer(const ScreenRenderer &) = delete;
    ScreenRenderer &operator=(const ScreenRenderer &) = delete;

    void draw(int drawableWidth, int drawableHeight);
    // Integer scaling with black borders (default) or the largest 16:15 fit.
    void setIntegerScale(bool integer) { _integerScale = integer; }
    // Mix the newest picture 50/50 with the one before (slow displays, see
    // EmulatorSession::blendPictures); off by default.
    void setBlend(bool blend) { _blend = blend; }
    // Pixel smoothing (pixel_scaler.h): each new picture is scaled once to
    // 2x on the CPU, then drawn like the plain one (smooth with linear
    // filtering). Sharp (default) uploads the picture as it is.
    void setPixelMode(PixelMode mode);
    PixelMode pixelMode() const { return _pixelMode; }
    // Milliseconds the last scaling took (0 for sharp), for the presentation log.
    double lastScaleMilliseconds() const { return _scaleMilliseconds; }
    // LAT: wait until the GPU has finished, so the driver never queues more
    // than the one picture being shown (no triple buffering behind our back).
    static void finish();
    // GL_VERSION and GL_RENDERER of the current context, for logs and menus.
    static std::string contextDescription();
    // RGBA of the current draw buffer, top row first (tests: --screen-snapshot).
    static std::vector<std::uint8_t> readPixels(int width, int height);
    std::uint64_t uploadCount() const { return _uploadCount; }

private:
    const ScreenFrames &_frames;
    std::uint64_t _uploadedFrame = 0;
    std::uint64_t _uploadCount = 0;
    unsigned _program = 0;
    unsigned _vertices = 0;
    unsigned _texture = 0;
    unsigned _previousTexture = 0;
    int _blendLocation = -1;
    std::uint64_t _previousFor = 0;
    bool _blend = false;
    bool _integerScale = true;
    PixelMode _pixelMode = PixelMode::Sharp;
    double _scaleMilliseconds = 0.0;
    std::vector<std::uint32_t> _source, _scaled; // CPU scaling buffers.
    void allocateTextures();
    void upload(const ScreenFrames::Pixels &picture);
};

} // namespace matnes
