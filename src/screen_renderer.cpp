#include "screen_renderer.h"

#include "pixel_scaler_shaders.h"

// PI2: only the OpenGL ES 2.0 subset (GLSL ES 1.00, no VAO, no texture
// storage, no gl_VertexID), so the same code runs on ES 2.0 (Pi Zero 2 W,
// WebGL 1) and on ES 3.x / WebGL 2, which accept ES 2.0 programs.
#include <GLES2/gl2.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace matnes {
namespace {

// One triangle covering the viewport: p = (0,0), (2,0), (0,2).
constexpr auto vertexSource = R"(#version 100
attribute vec2 corner;
varying vec2 uv;
void main() {
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
    uv = vec2(corner.x, 1.0 - corner.y);
}
)";

constexpr auto fragmentSource = R"(#version 100
precision mediump float;
varying vec2 uv;
uniform sampler2D screenTexture;
uniform sampler2D previousTexture;
uniform float blend; // 0: newest picture only; 0.5: the last two mixed (slow displays).
void main() {
    gl_FragColor = mix(texture2D(screenTexture, uv), texture2D(previousTexture, uv), blend);
}
)";

constexpr std::array<GLfloat, 6> corners{0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 2.0f};
constexpr GLuint cornerAttribute = 0;

constexpr int width = ScreenFrames::width;
constexpr int height = ScreenFrames::height;

// A fragment shader may come in parts (the scalers: a shared header and their own code).
void attachShader(GLuint program, GLenum kind, std::initializer_list<const char *> parts) {
    const auto shader = glCreateShader(kind);
    if (!shader) throw std::runtime_error("Could not create screen shader");
    const std::vector<const char *> sources(parts);
    glShaderSource(shader, static_cast<GLsizei>(sources.size()), sources.data(), nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        std::array<char, 1024> log{};
        glGetShaderInfoLog(shader, log.size(), nullptr, log.data());
        glDeleteShader(shader);
        throw std::runtime_error(std::string("Screen shader: ") + log.data());
    }
    glAttachShader(program, shader);
    glDeleteShader(shader);
}

GLuint createProgram(std::initializer_list<const char *> fragmentParts) {
    const auto program = glCreateProgram();
    if (!program) throw std::runtime_error("Could not create screen program");
    try {
        attachShader(program, GL_VERTEX_SHADER, {vertexSource});
        attachShader(program, GL_FRAGMENT_SHADER, fragmentParts);
        glBindAttribLocation(program, cornerAttribute, "corner");
        glLinkProgram(program);
        GLint ok = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) {
            std::array<char, 1024> log{};
            glGetProgramInfoLog(program, log.size(), nullptr, log.data());
            throw std::runtime_error(std::string("Screen program: ") + log.data());
        }
        return program;
    }
    catch (...) {
        glDeleteProgram(program);
        throw;
    }
}

// A texture of the given size; ES 2.0 has no immutable storage: allocate
// here, upload with SubImage. No mipmaps are needed with CLAMP_TO_EDGE (and
// 512x480 is fine without NPOT extensions).
GLuint createTexture(int textureWidth, int textureHeight) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, textureWidth, textureHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return texture;
}

// The scalers compute exact integers in floats (pixel_scaler_shaders.h).
bool fragmentHighpAvailable() {
    GLint range[2] = {0, 0};
    GLint precision = 0;
    glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &precision);
    return precision >= 23;
}

} // namespace

ScreenRenderer::ScreenRenderer(const ScreenFrames &frames)
    : _frames(frames), _program(createProgram({fragmentSource})) {
    glGenBuffers(1, &_vertices);
    glBindBuffer(GL_ARRAY_BUFFER, _vertices);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners.data(), GL_STATIC_DRAW);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    createLayer(_current);
    createLayer(_previous);
    glUseProgram(_program);
    glUniform1i(glGetUniformLocation(_program, "screenTexture"), 0);
    glUniform1i(glGetUniformLocation(_program, "previousTexture"), 1);
    _blendLocation = glGetUniformLocation(_program, "blend");
    if (glGetError() != GL_NO_ERROR) {
        deleteLayer(_previous);
        deleteLayer(_current);
        glDeleteBuffers(1, &_vertices);
        glDeleteProgram(_program);
        throw std::runtime_error("Could not initialize the screen texture");
    }
}

ScreenRenderer::~ScreenRenderer() {
    deleteLayer(_previous);
    deleteLayer(_current);
    if (_banner) glDeleteTextures(1, &_banner);
    for (const unsigned program : _scalePrograms) {
        if (program) glDeleteProgram(program);
    }
    glDeleteBuffers(1, &_vertices);
    glDeleteProgram(_program);
}

// The source texture now; the scaled one and its framebuffer when a
// smoothing mode is first chosen (sharp never needs them).
void ScreenRenderer::createLayer(Layer &layer) { layer.source = createTexture(width, height); }

void ScreenRenderer::deleteLayer(Layer &layer) {
    if (layer.framebuffer) glDeleteFramebuffers(1, &layer.framebuffer);
    if (layer.scaled) glDeleteTextures(1, &layer.scaled);
    glDeleteTextures(1, &layer.source);
    layer = Layer{};
}

void ScreenRenderer::setPixelMode(PixelMode mode) {
    if (mode == _pixelMode) return;
    _pixelMode = mode;
    _current.number = _previous.number = 0; // Upload (and scale) again.
    _scaleMilliseconds = 0.0;
    _gpuScaling = false;
    if (mode == PixelMode::Sharp) return;
    GLint target = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
    bool framebuffersComplete = true;
    for (Layer *layer : {&_current, &_previous}) {
        if (layer->scaled) continue;
        layer->scaled = createTexture(2 * width, 2 * height);
        glGenFramebuffers(1, &layer->framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, layer->framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, layer->scaled, 0);
        framebuffersComplete = framebuffersComplete && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(target));
    configureScaled();
    unsigned &program = _scalePrograms[mode == PixelMode::Rounded ? 0 : 1];
    if (!program && fragmentHighpAvailable()) {
        try {
            program = createProgram({shaders::scalerHeader, mode == PixelMode::Rounded ? shaders::mmpxSource : shaders::xbrSource});
            glUseProgram(program);
            glUniform1i(glGetUniformLocation(program, "source"), 0);
            glUniform2f(glGetUniformLocation(program, "sourceSize"), static_cast<float>(width), static_cast<float>(height));
        } catch (const std::exception &) {
            program = 0; // The CPU scales instead.
        }
    }
    _gpuScaling = program != 0 && framebuffersComplete && _current.framebuffer && _previous.framebuffer;
}

// Smooth is drawn with linear filtering, rounded with nearest (it is palette-exact).
void ScreenRenderer::configureScaled() {
    const GLint filter = _pixelMode == PixelMode::Smooth ? GL_LINEAR : GL_NEAREST;
    for (const Layer *layer : {&_current, &_previous}) {
        glBindTexture(GL_TEXTURE_2D, layer->scaled);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    }
}

void ScreenRenderer::bindTriangle() const {
    // Two renderers (game and menu) share the context: bind our own state.
    glBindBuffer(GL_ARRAY_BUFFER, _vertices);
    glEnableVertexAttribArray(cornerAttribute);
    glVertexAttribPointer(cornerAttribute, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
}

// Uploads a picture into the layer and, for rounded and smooth, scales it
// once into the layer's 2x texture. Leaves the layer's framebuffer bound.
void ScreenRenderer::upload(Layer &layer, const ScreenFrames::Pixels &picture, std::uint64_t number) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, layer.source);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, picture.data());
    layer.number = number;
    if (_pixelMode == PixelMode::Sharp) return;
    if (_gpuScaling) {
        glBindFramebuffer(GL_FRAMEBUFFER, layer.framebuffer);
        glViewport(0, 0, 2 * width, 2 * height);
        glUseProgram(_scalePrograms[_pixelMode == PixelMode::Rounded ? 0 : 1]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    _source.resize(static_cast<std::size_t>(width * height));
    std::memcpy(_source.data(), picture.data(), _source.size() * sizeof(std::uint32_t));
    _scaled.resize(4 * _source.size());
    scale2x(_pixelMode, _source, width, height, _scaled);
    _scaleMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    glBindTexture(GL_TEXTURE_2D, layer.scaled);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2 * width, 2 * height, GL_RGBA, GL_UNSIGNED_BYTE, _scaled.data());
}

std::vector<std::uint32_t> ScreenRenderer::readScaled() {
    if (_pixelMode == PixelMode::Sharp || _current.number == 0) return {};
    if (!_gpuScaling) return _scaled;
    GLint target = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(4 * width * height));
    glBindFramebuffer(GL_FRAMEBUFFER, _current.framebuffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    // Framebuffer row 0 holds the top picture row (as in the source texture).
    glReadPixels(0, 0, 2 * width, 2 * height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(target));
    return pixels;
}

void ScreenRenderer::setBanner(const std::vector<std::uint8_t> &rgba, int bannerWidth, int bannerHeight) {
    if (rgba.empty() || bannerWidth <= 0 || bannerHeight <= 0) {
        _bannerHeight = 0;
        return;
    }
    if (!_banner) _banner = createTexture(bannerWidth, bannerHeight);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, _banner);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, bannerWidth, bannerHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    _bannerHeight = bannerHeight;
}

void ScreenRenderer::draw(int drawableWidth, int drawableHeight) {
    if (drawableWidth <= 0 || drawableHeight <= 0) return;
    GLint target = 0; // The window's framebuffer (0 on most platforms).
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
    bindTriangle();

    // New pictures: uploaded (and scaled) once each. While blending, the
    // picture shown so far becomes the previous one without a second upload.
    const auto number = _frames.number();
    const bool blend = _blend && number > 1;
    if (number != 0 && number != _current.number) {
        if (blend && _current.number == number - 1) std::swap(_current, _previous);
        upload(_current, _frames.completed(), number);
        ++_uploadCount;
    }
    if (blend && _previous.number != number - 1) upload(_previous, _frames.previous(), number - 1);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(target));

    const int scale = _integerScale ? std::min(drawableWidth / width, drawableHeight / height) : 0;
    // Preserve 16:15. Use integer scaling whenever at least 1x fits.
    const int drawWidth = scale > 0 ? scale * width
                                    : std::min(drawableWidth, drawableHeight * 16 / 15);
    const int drawHeight = scale > 0 ? scale * height : drawWidth * 15 / 16;
    const int left = (drawableWidth - drawWidth) / 2, bottom = (drawableHeight - drawHeight) / 2;

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (number == 0) return;
    glViewport(left, bottom, drawWidth, drawHeight);
    glUseProgram(_program);
    const bool scaled = _pixelMode != PixelMode::Sharp;
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, scaled ? _previous.scaled : _previous.source);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scaled ? _current.scaled : _current.source);
    glUniform1f(_blendLocation, blend ? 0.5f : 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    if (_bannerHeight > 0) { // Over the top rows of the picture.
        const int bannerHeight = (drawHeight * _bannerHeight + height / 2) / height;
        glViewport(left, bottom + drawHeight - bannerHeight, drawWidth, bannerHeight);
        glBindTexture(GL_TEXTURE_2D, _banner);
        glUniform1f(_blendLocation, 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
}

void ScreenRenderer::finish() { glFinish(); }

std::vector<std::uint8_t> ScreenRenderer::readPixels(int drawableWidth, int drawableHeight) {
    const auto w = static_cast<std::size_t>(std::max(drawableWidth, 0));
    const auto h = static_cast<std::size_t>(std::max(drawableHeight, 0));
    std::vector<std::uint8_t> bottomUp(w * h * 4), topDown(w * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, drawableWidth, drawableHeight, GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());
    for (std::size_t y = 0; y < h; ++y) {
        std::copy_n(bottomUp.begin() + static_cast<std::ptrdiff_t>((h - 1 - y) * w * 4), w * 4,
                    topDown.begin() + static_cast<std::ptrdiff_t>(y * w * 4));
    }
    return topDown;
}

std::string ScreenRenderer::contextDescription() {
    const auto text = [](GLenum name) {
        const auto *value = reinterpret_cast<const char *>(glGetString(name));
        return std::string(value ? value : "?");
    };
    return text(GL_VERSION) + " (" + text(GL_RENDERER) + ")";
}

} // namespace matnes
