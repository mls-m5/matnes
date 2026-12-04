#include "machine.h"
#include "screen_renderer.h"

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <emscripten/html5_webgl.h>
#include <exception>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

namespace {

std::unique_ptr<matnes::Machine> machine;
matnes::ScreenTestPattern pattern;
std::unique_ptr<matnes::ScreenRenderer> renderer;
EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = 0;
int screenWidth = 0;
int screenHeight = 0;

void animateScreen() {
    if (screenWidth > 0 && screenHeight > 0 &&
        pattern.advance(matnes::ScreenTestPattern::Clock::now())) {
        renderer->draw(screenWidth, screenHeight);
    }
}
std::string error;
std::string renderError;
constexpr auto canvasSelector = "#screen";
constexpr unsigned maxRomSize = 8 * 1024 * 1024;
constexpr unsigned maxBatch = 30000;

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE const char *matnes_draw_screen(int width, int height) {
    if (width <= 0 || height <= 0) {
        screenWidth = screenHeight = 0;
        return nullptr;
    }

    if (!context) {
        EmscriptenWebGLContextAttributes attributes;
        emscripten_webgl_init_context_attributes(&attributes);
        attributes.majorVersion = 2;
        attributes.alpha = false;
        attributes.antialias = false;
        attributes.depth = false;
        attributes.stencil = false;
        const auto created = emscripten_webgl_create_context(canvasSelector, &attributes);
        if (created <= 0) return "WebGL 2 is unavailable";
        context = created;
    }
    if (emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS) {
        return "Could not activate the WebGL context";
    }

    int canvasWidth = 0, canvasHeight = 0;
    emscripten_get_canvas_element_size(canvasSelector, &canvasWidth, &canvasHeight);
    if ((width != canvasWidth || height != canvasHeight) &&
        emscripten_set_canvas_element_size(canvasSelector, width, height) != EMSCRIPTEN_RESULT_SUCCESS) {
        return "Could not resize the canvas";
    }

    try {
        if (!renderer) {
            renderer = std::make_unique<matnes::ScreenRenderer>(pattern.frames());
            pattern.advance(matnes::ScreenTestPattern::Clock::now());
            emscripten_set_main_loop(animateScreen, 0, false);
        }
        screenWidth = width;
        screenHeight = height;
        renderer->draw(width, height);
        return nullptr;
    }
    catch (const std::exception &e) {
        renderError = e.what();
        return renderError.c_str();
    }
}

// region: 0 = from the board profile, 1 = NTSC, 2 = PAL (explicit override).
EMSCRIPTEN_KEEPALIVE int matnes_load(const char *data, unsigned size, unsigned region) {
    machine.reset();
    error.clear();
    if (!data || size < 16 || size > maxRomSize) {
        error = "Invalid ROM file size";
        return 0;
    }
    if (region > 2) {
        error = "Invalid region";
        return 0;
    }
    try {
        std::istringstream input(std::string(data, size), std::ios::binary);
        std::optional<matnes::Region> chosen;
        if (region == 1) chosen = matnes::Region::Ntsc;
        if (region == 2) chosen = matnes::Region::Pal;
        machine = std::make_unique<matnes::Machine>(matnes::cartrige::loadRom(input), chosen);
        return 1;
    }
    catch (const std::exception &e) {
        error = e.what();
        return 0;
    }
}

EMSCRIPTEN_KEEPALIVE int matnes_tick(unsigned ticks) {
    if (!machine || ticks > maxBatch || !error.empty()) {
        return -1;
    }
    try {
        for (unsigned i = 0; i < ticks; ++i) {
            machine->tick();
        }
        return static_cast<int>(ticks);
    }
    catch (const std::exception &e) {
        error = e.what();
        return -1;
    }
}

EMSCRIPTEN_KEEPALIVE unsigned matnes_pc() {
    return machine ? machine->cpu().PC() : 0;
}

EMSCRIPTEN_KEEPALIVE unsigned matnes_accumulator() {
    return machine ? machine->cpu().A() : 0;
}

EMSCRIPTEN_KEEPALIVE unsigned matnes_read_ram(unsigned address) {
    return machine && address < 0x800 ? machine->peek(address).value_or(0) : 0;
}

// Region the loaded machine runs: 0 = NTSC, 1 = PAL, -1 = nothing loaded.
EMSCRIPTEN_KEEPALIVE int matnes_region() {
    if (!machine) return -1;
    return machine->timing().region == matnes::Region::Pal ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE const char *matnes_error() {
    return error.c_str();
}

} // extern "C"
