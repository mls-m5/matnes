#include "screen_renderer.h"

#include <GLES3/gl3.h>
#include <algorithm>
#include <array>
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
    glGenVertexArrays(1, &_vao);
    glGenTextures(1, &_texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, _texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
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
    glBindVertexArray(_vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, _texture);
    const auto number = _frames.number();
    if (number == 0) return;
    if (number != _uploadedFrame) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA,
                        GL_UNSIGNED_BYTE, _frames.completed().data());
        _uploadedFrame = number;
        ++_uploadCount;
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void ScreenRenderer::finish() { glFinish(); }

} // namespace matnes
