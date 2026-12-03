#include "screen_renderer.h"

#include <GLES3/gl3.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace matnes {
namespace {

constexpr auto vertexSource = R"(#version 300 es
out vec2 uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    uv = vec2(p.x, 1.0 - p.y);
}
)";

constexpr auto fragmentSource = R"(#version 300 es
precision highp float;
in vec2 uv;
uniform sampler2D screenTexture;
out vec4 color;
void main() {
    color = texture(screenTexture, uv);
}
)";

using Pixel = std::array<std::uint8_t, 4>;

constexpr auto makeTestPattern() {
    constexpr int width = ScreenRenderer::width;
    constexpr int height = ScreenRenderer::height;
    std::array<Pixel, width * height> pixels{};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            Pixel pixel = ((x / 8 + y / 8) % 2 == 0)
                              ? Pixel{34, 41, 58, 255}
                              : Pixel{58, 68, 90, 255};
            if (y < 32 && x < 32) pixel = {244, 67, 54, 255};
            if (y < 32 && x >= width - 32) pixel = {76, 195, 91, 255};
            if (y >= height - 32 && x < 32) pixel = {66, 133, 255, 255};
            if (y >= height - 32 && x >= width - 32) pixel = {255, 219, 59, 255};
            pixels[y * width + x] = pixel;
        }
    }
    return pixels;
}

// The first row in this data is the top of the test image.
constexpr auto testPattern = makeTestPattern();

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

ScreenRenderer::ScreenRenderer() : _program(createProgram()) {
    glGenVertexArrays(1, &_vao);
    glGenTextures(1, &_texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, _texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, testPattern.data());
    glUseProgram(_program);
    glUniform1i(glGetUniformLocation(_program, "screenTexture"), 0);
    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &_texture);
        glDeleteVertexArrays(1, &_vao);
        glDeleteProgram(_program);
        throw std::runtime_error("Could not initialize the screen texture");
    }
}

ScreenRenderer::~ScreenRenderer() {
    glDeleteTextures(1, &_texture);
    glDeleteVertexArrays(1, &_vao);
    glDeleteProgram(_program);
}

void ScreenRenderer::draw(int drawableWidth, int drawableHeight) const {
    if (drawableWidth <= 0 || drawableHeight <= 0) return;

    const int scale = std::min(drawableWidth / width, drawableHeight / height);
    // Preserve 16:15. Use integer scaling whenever at least 1x fits.
    const int drawWidth = scale > 0 ? scale * width
                                    : std::min(drawableWidth, drawableHeight * 16 / 15);
    const int drawHeight = scale > 0 ? scale * height : drawWidth * 15 / 16;

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport((drawableWidth - drawWidth) / 2, (drawableHeight - drawHeight) / 2,
               drawWidth, drawHeight);
    glUseProgram(_program);
    glBindVertexArray(_vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, _texture);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

} // namespace matnes
