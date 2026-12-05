#include "screen_renderer.h"

// PI2: only the OpenGL ES 2.0 subset (GLSL ES 1.00, no VAO, no texture
// storage, no gl_VertexID), so the same code runs on ES 2.0 (Pi Zero 2 W,
// WebGL 1) and on ES 3.x / WebGL 2, which accept ES 2.0 programs.
#include <GLES2/gl2.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <string>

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

void attachShader(GLuint program, GLenum kind, const char *source) {
    const auto shader = glCreateShader(kind);
    if (!shader) throw std::runtime_error("Could not create screen shader");
    glShaderSource(shader, 1, &source, nullptr);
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

GLuint createProgram() {
    const auto program = glCreateProgram();
    if (!program) throw std::runtime_error("Could not create screen program");
    try {
        attachShader(program, GL_VERTEX_SHADER, vertexSource);
        attachShader(program, GL_FRAGMENT_SHADER, fragmentSource);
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

} // namespace

ScreenRenderer::ScreenRenderer(const ScreenFrames &frames)
    : _frames(frames), _program(createProgram()) {
    glGenBuffers(1, &_vertices);
    glBindBuffer(GL_ARRAY_BUFFER, _vertices);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners.data(), GL_STATIC_DRAW);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenTextures(1, &_texture);
    glGenTextures(1, &_previousTexture);
    allocateTextures();
    glUseProgram(_program);
    glUniform1i(glGetUniformLocation(_program, "screenTexture"), 0);
    glUniform1i(glGetUniformLocation(_program, "previousTexture"), 1);
    _blendLocation = glGetUniformLocation(_program, "blend");
    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &_previousTexture);
        glDeleteTextures(1, &_texture);
        glDeleteBuffers(1, &_vertices);
        glDeleteProgram(_program);
        throw std::runtime_error("Could not initialize the screen texture");
    }
}

// Both textures at the current mode's size and filter. ES 2.0 has no
// immutable storage: allocate here, upload with SubImage; no mipmaps are
// needed with CLAMP_TO_EDGE (and 512x480 is fine without NPOT extensions).
void ScreenRenderer::allocateTextures() {
    const int scale = _pixelMode == PixelMode::Sharp ? 1 : 2;
    const GLint filter = _pixelMode == PixelMode::Smooth ? GL_LINEAR : GL_NEAREST;
    const GLuint units[2] = {GL_TEXTURE0, GL_TEXTURE1};
    const unsigned textures[2] = {_texture, _previousTexture};
    for (int i = 0; i < 2; ++i) {
        glActiveTexture(units[i]);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, scale * width, scale * height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
    glActiveTexture(GL_TEXTURE0);
}

void ScreenRenderer::setPixelMode(PixelMode mode) {
    if (mode == _pixelMode) return;
    _pixelMode = mode;
    allocateTextures();
    _uploadedFrame = 0; // Upload (and scale) again at the new size.
    _previousFor = 0;
    _scaleMilliseconds = 0.0;
}

// Uploads a picture into the bound texture, scaled for the current mode.
void ScreenRenderer::upload(const ScreenFrames::Pixels &picture) {
    if (_pixelMode == PixelMode::Sharp) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, picture.data());
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    _source.resize(static_cast<std::size_t>(width * height));
    std::memcpy(_source.data(), picture.data(), _source.size() * sizeof(std::uint32_t));
    _scaled.resize(4 * _source.size());
    scale2x(_pixelMode, _source, width, height, _scaled);
    _scaleMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2 * width, 2 * height, GL_RGBA, GL_UNSIGNED_BYTE, _scaled.data());
}

ScreenRenderer::~ScreenRenderer() {
    glDeleteTextures(1, &_previousTexture);
    glDeleteTextures(1, &_texture);
    glDeleteBuffers(1, &_vertices);
    glDeleteProgram(_program);
}

void ScreenRenderer::draw(int drawableWidth, int drawableHeight) {
    if (drawableWidth <= 0 || drawableHeight <= 0) return;

    const int scale = _integerScale ? std::min(drawableWidth / width, drawableHeight / height) : 0;
    // Preserve 16:15. Use integer scaling whenever at least 1x fits.
    const int drawWidth = scale > 0 ? scale * width
                                    : std::min(drawableWidth, drawableHeight * 16 / 15);
    const int drawHeight = scale > 0 ? scale * height : drawWidth * 15 / 16;

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport((drawableWidth - drawWidth) / 2, (drawableHeight - drawHeight) / 2,
               drawWidth, drawHeight);
    glUseProgram(_program);
    // Two renderers (game and menu) share the context: bind our own state.
    glBindBuffer(GL_ARRAY_BUFFER, _vertices);
    glEnableVertexAttribArray(cornerAttribute);
    glVertexAttribPointer(cornerAttribute, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    const auto number = _frames.number();
    if (number == 0) return;
    // The previous picture only while blending, once per new picture.
    const bool blend = _blend && number > 1;
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, _previousTexture);
    if (blend && _previousFor != number) {
        upload(_frames.previous());
        _previousFor = number;
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, _texture);
    if (number != _uploadedFrame) {
        upload(_frames.completed());
        _uploadedFrame = number;
        ++_uploadCount;
    }
    glUniform1f(_blendLocation, blend ? 0.5f : 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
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
