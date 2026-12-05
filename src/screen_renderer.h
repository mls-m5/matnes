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
    // Pixel smoothing (pixel_scaler.h): each new picture is uploaded as it
    // is (as for sharp), then scaled once to 2x by a fragment shader into a
    // 512x480 texture (render to texture, core in ES 2.0), which is drawn
    // like the plain picture (smooth with linear filtering). The CPU work is
    // the same as for sharp. Without a usable framebuffer the CPU code scales.
    void setPixelMode(PixelMode mode);
    PixelMode pixelMode() const { return _pixelMode; }
    // True when rounded or smooth scale on the GPU (false: sharp, or the CPU fallback).
    bool gpuScaling() const { return _gpuScaling; }
    // Milliseconds of CPU time the last scaling took (the fallback only).
    double lastScaleMilliseconds() const { return _scaleMilliseconds; }
    // The scaled newest picture, top row first, 512x480 RGBA (empty for
    // sharp); tests compare it with scale2x on the CPU.
    std::vector<std::uint32_t> readScaled();
    // A strip drawn over the top of the picture (the slowness warning):
    // width x height RGBA, stretched over the picture's width and drawn
    // height / 240 of its height. Uploaded here, so call it only when the
    // strip changes. An empty image removes it.
    void setBanner(const std::vector<std::uint8_t> &rgba, int width, int height);
    // LAT: wait until the GPU has finished, so the driver never queues more
    // than the one picture being shown (no triple buffering behind our back).
    static void finish();
    // GL_VERSION and GL_RENDERER of the current context, for logs and menus.
    static std::string contextDescription();
    // RGBA of the current draw buffer, top row first (tests: --screen-snapshot).
    static std::vector<std::uint8_t> readPixels(int width, int height);
    std::uint64_t uploadCount() const { return _uploadCount; }

private:
    // One picture: as emulated (source) and, for rounded and smooth, scaled
    // to 2x in its own texture through its framebuffer.
    struct Layer {
        unsigned source = 0;
        unsigned scaled = 0;
        unsigned framebuffer = 0;
        std::uint64_t number = 0; // Picture number held (0: none).
    };
    const ScreenFrames &_frames;
    std::uint64_t _uploadCount = 0;
    unsigned _program = 0;
    unsigned _scalePrograms[2] = {0, 0}; // Rounded, smooth (made when first used).
    unsigned _vertices = 0;
    Layer _current, _previous;
    int _blendLocation = -1;
    bool _blend = false;
    bool _integerScale = true;
    PixelMode _pixelMode = PixelMode::Sharp;
    bool _gpuScaling = false;
    double _scaleMilliseconds = 0.0;
    std::vector<std::uint32_t> _source, _scaled; // CPU fallback buffers.
    unsigned _banner = 0;
    int _bannerHeight = 0; // In picture rows; 0: no banner.
    void createLayer(Layer &layer);
    void deleteLayer(Layer &layer);
    void configureScaled();
    void upload(Layer &layer, const ScreenFrames::Pixels &picture, std::uint64_t number);
    void bindTriangle() const;
};

} // namespace matnes
