#pragma once

namespace matnes {

// Owns GL objects. Construct, draw and destroy with the context current.
class ScreenRenderer {
public:
    static constexpr int width = 256;
    static constexpr int height = 240;

    ScreenRenderer();
    ~ScreenRenderer();
    ScreenRenderer(const ScreenRenderer &) = delete;
    ScreenRenderer &operator=(const ScreenRenderer &) = delete;

    void draw(int drawableWidth, int drawableHeight) const;

private:
    unsigned _program = 0;
    unsigned _vao = 0;
    unsigned _texture = 0;
};

} // namespace matnes
