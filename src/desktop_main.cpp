#include "emulator_session.h"
#include "screen_renderer.h"

#include <SDL.h>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// matnes [ROM.nes] [--region 60hz|pal|profile] [--exit-after N]
// --exit-after quits after N emulated pictures and prints the picture count,
// RAM $0010..0013 and $6000 (smoke tests through the real frontend loop).
// Without a ROM the window shows the scrolling screen test pattern.
// Keys: arrows, X = A, Z = B, Right Shift/Backspace = Select, Enter = Start,
// P = pause, R = reset, Escape = quit. The first SDL game controller also works.

namespace {

class Sdl {
public:
    Sdl() {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) throw std::runtime_error(SDL_GetError());
    }
    ~Sdl() { SDL_Quit(); }
};

void setAttribute(SDL_GLattr attribute, int value) {
    if (SDL_GL_SetAttribute(attribute, value) != 0) throw std::runtime_error(SDL_GetError());
}

uint8_t keyButton(SDL_Keycode key) {
    using namespace matnes::button;
    switch (key) {
    case SDLK_x: return a;
    case SDLK_z: return b;
    case SDLK_RSHIFT:
    case SDLK_BACKSPACE: return matnes::button::select;
    case SDLK_RETURN: return start;
    case SDLK_UP: return up;
    case SDLK_DOWN: return down;
    case SDLK_LEFT: return left;
    case SDLK_RIGHT: return right;
    default: return 0;
    }
}

uint8_t padButtons(SDL_GameController *pad) {
    using namespace matnes::button;
    if (!pad) return 0;
    uint8_t mask = 0;
    const auto held = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(pad, b) != 0; };
    const auto axis = [&](SDL_GameControllerAxis a) { return SDL_GameControllerGetAxis(pad, a); };
    if (held(SDL_CONTROLLER_BUTTON_A)) mask |= b; // Bottom face button = NES B, right = NES A.
    if (held(SDL_CONTROLLER_BUTTON_B)) mask |= a;
    if (held(SDL_CONTROLLER_BUTTON_BACK)) mask |= matnes::button::select;
    if (held(SDL_CONTROLLER_BUTTON_START)) mask |= start;
    if (held(SDL_CONTROLLER_BUTTON_DPAD_UP) || axis(SDL_CONTROLLER_AXIS_LEFTY) < -16000) mask |= up;
    if (held(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || axis(SDL_CONTROLLER_AXIS_LEFTY) > 16000) mask |= down;
    if (held(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || axis(SDL_CONTROLLER_AXIS_LEFTX) < -16000) mask |= left;
    if (held(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || axis(SDL_CONTROLLER_AXIS_LEFTX) > 16000) mask |= right;
    return mask;
}

struct Options {
    std::optional<std::string> rom;
    matnes::RegionMode region = matnes::RegionMode::Hz60;
    uint64_t exitAfter = 0;
};

Options parse(int argc, char **argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--region" && i + 1 < argc) {
            const std::string_view value(argv[++i]);
            if (value == "60hz" || value == "ntsc") options.region = matnes::RegionMode::Hz60;
            else if (value == "pal") options.region = matnes::RegionMode::Pal50;
            else if (value == "profile") options.region = matnes::RegionMode::Profile;
            else throw std::invalid_argument("--region must be 60hz, pal or profile");
        } else if (arg == "--exit-after" && i + 1 < argc) {
            options.exitAfter = std::stoull(argv[++i]);
            if (options.exitAfter == 0) throw std::invalid_argument("--exit-after needs a positive count");
        } else if (!arg.starts_with("--") && !options.rom) {
            options.rom = std::string(arg);
        } else {
            throw std::invalid_argument("usage: matnes [ROM.nes] [--region 60hz|pal|profile] [--exit-after N]");
        }
    }
    return options;
}

double seconds() {
    return static_cast<double>(SDL_GetPerformanceCounter()) / static_cast<double>(SDL_GetPerformanceFrequency());
}

int run(const Options &options) {
    matnes::EmulatorSession session;
    if (options.rom) {
        std::ifstream file(*options.rom, std::ios::binary);
        if (!file) throw std::runtime_error("cannot open " + *options.rom);
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
        if (!session.load(bytes, options.region)) throw std::runtime_error(session.error());
        std::fprintf(stderr, "matnes: %s (%.3f pictures/s)\n", session.description().c_str(),
                     session.picturesPerSecond());
    }

    const Sdl sdl;
    setAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    setAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    setAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    setAttribute(SDL_GL_DOUBLEBUFFER, 1);
    const std::string title = options.rom ? "matnes – " + *options.rom : "matnes – screen test";
    const std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         3 * matnes::ScreenFrames::width, 3 * matnes::ScreenFrames::height,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI),
        SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());
    const std::unique_ptr<void, decltype(&SDL_GL_DeleteContext)> context(SDL_GL_CreateContext(window.get()),
                                                                         SDL_GL_DeleteContext);
    if (!context) throw std::runtime_error(SDL_GetError());
    SDL_GL_SetSwapInterval(1); // Present once per display refresh; the pacer follows it.

    matnes::ScreenTestPattern pattern;
    const matnes::ScreenFrames &shown = session.frames() ? *session.frames() : pattern.frames();
    matnes::ScreenRenderer renderer(shown);
    SDL_GameController *pad = nullptr;
    uint8_t keys = 0;

    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_QUIT: return 0;
            case SDL_KEYDOWN:
                if (event.key.keysym.sym == SDLK_ESCAPE) return 0;
                if (event.key.repeat) break;
                if (event.key.keysym.sym == SDLK_p) session.setPaused(!session.paused());
                if (event.key.keysym.sym == SDLK_r) session.reset();
                keys |= keyButton(event.key.keysym.sym);
                break;
            case SDL_KEYUP: keys &= static_cast<uint8_t>(~keyButton(event.key.keysym.sym)); break;
            case SDL_WINDOWEVENT:
                if (event.window.event == SDL_WINDOWEVENT_CLOSE) return 0;
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) keys = 0; // No stuck buttons.
                break;
            case SDL_CONTROLLERDEVICEADDED:
                if (!pad) pad = SDL_GameControllerOpen(event.cdevice.which);
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (pad && SDL_GameControllerGetJoystick(pad) &&
                    SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == event.cdevice.which) {
                    SDL_GameControllerClose(pad);
                    pad = nullptr;
                }
                break;
            default: break;
            }
        }
        if (session.loaded()) {
            session.setButtons(0, static_cast<uint8_t>(keys | padButtons(pad)));
            session.advance(seconds()); // Emulate first, then present the newest whole picture.
            if (!session.loaded()) throw std::runtime_error("emulation stopped: " + session.error());
            if (options.exitAfter != 0 && session.pictureNumber() >= options.exitAfter) {
                const auto byte = [&](uint16_t address) { return session.machine()->peek(address).value_or(0); };
                std::printf("pictures=%llu $0010=%02X %02X %02X %02X $6000=%02X\n",
                            static_cast<unsigned long long>(session.pictureNumber()), byte(0x10), byte(0x11),
                            byte(0x12), byte(0x13), byte(0x6000));
                return 0;
            }
        } else {
            pattern.advance(matnes::ScreenTestPattern::Clock::now());
        }
        int width = 0, height = 0;
        SDL_GL_GetDrawableSize(window.get(), &width, &height);
        renderer.draw(width, height);
        const double before = seconds();
        SDL_GL_SwapWindow(window.get()); // Blocks until the next refresh with vsync.
        if (seconds() - before < 0.002) SDL_Delay(1); // No vsync (e.g. offscreen): do not spin.
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        return run(parse(argc, argv));
    } catch (const std::exception &error) {
        std::fprintf(stderr, "matnes: %s\n", error.what());
        return 1;
    }
}
