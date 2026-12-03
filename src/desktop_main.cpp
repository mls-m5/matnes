#include "screen_renderer.h"

#include <SDL.h>
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace {

class Video {
public:
    Video() {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) throw std::runtime_error(SDL_GetError());
    }
    ~Video() { SDL_Quit(); }
};

void setAttribute(SDL_GLattr attribute, int value) {
    if (SDL_GL_SetAttribute(attribute, value) != 0) {
        throw std::runtime_error(SDL_GetError());
    }
}

void showScreen() {
    const Video video;
    setAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    setAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    setAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    setAttribute(SDL_GL_DOUBLEBUFFER, 1);

    const std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("matnes – screen test", SDL_WINDOWPOS_CENTERED,
                         SDL_WINDOWPOS_CENTERED, 3 * matnes::ScreenFrames::width,
                         3 * matnes::ScreenFrames::height,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI),
        SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());

    const std::unique_ptr<void, decltype(&SDL_GL_DeleteContext)> context(
        SDL_GL_CreateContext(window.get()), SDL_GL_DeleteContext);
    if (!context) throw std::runtime_error(SDL_GetError());
    SDL_GL_SetSwapInterval(1);

    matnes::ScreenTestPattern pattern;
    matnes::ScreenRenderer renderer(pattern.frames());
    const auto redraw = [&] {
        int width = 0, height = 0;
        SDL_GL_GetDrawableSize(window.get(), &width, &height);
        renderer.draw(width, height);
        SDL_GL_SwapWindow(window.get());
    };
    pattern.advance(matnes::ScreenTestPattern::Clock::now());
    redraw();

    for (;;) {
        SDL_Event event;
        bool repaint = false;
        if (SDL_WaitEventTimeout(&event, 8)) {
            do {
                if (event.type == SDL_QUIT) return;
                if (event.type == SDL_WINDOWEVENT) {
                    switch (event.window.event) {
                    case SDL_WINDOWEVENT_CLOSE:
                        return;
                    case SDL_WINDOWEVENT_EXPOSED:
                    case SDL_WINDOWEVENT_SIZE_CHANGED:
                        repaint = true;
                        break;
                    }
                }
            } while (SDL_PollEvent(&event));
        }
        if (pattern.advance(matnes::ScreenTestPattern::Clock::now()) || repaint) redraw();
    }
}

} // namespace

int main(int, char **) {
    try {
        showScreen();
        return 0;
    }
    catch (const std::exception &error) {
        std::fprintf(stderr, "matnes: %s\n", error.what());
        return 1;
    }
}
