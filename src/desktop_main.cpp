#include "debug_view.h"
#include "emulator_session.h"
#include "nes_ppu.h"
#include "screen_renderer.h"

#include <SDL.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// matnes [ROM.nes] [--region 60hz|pal|profile] [--play REC.mnr] [--exit-after N]
//        [--debug-snapshot OUT.ppm]
// --exit-after quits after N emulated pictures and prints the picture count,
// RAM $0010..0013 and $6000 (smoke tests through the real frontend loop).
// Without a ROM the window shows the scrolling screen test pattern.
// Keys: arrows, X = A, Z = B, Right Shift/Backspace = Select, Enter = Start,
// P = pause, R = reset, Escape = quit. The first SDL game controller also works.
// Debugger (DBG2): F1 opens/closes the debug window; F2 pause/continue,
// F3 one instruction, F4 one picture. RAM search: F6 new search, F7 increased,
// F8 decreased, F10 unchanged, Shift+F10 changed; F11 locks the candidates
// (at most 16) at their current values, Shift+F11 unlocks all.
// States (ST3): 0-9 choose the slot, F5 save, F9 load (also kept as
// ROM.slotN.mnss next to the ROM), hold Tab to rewind, F12 start/stop an
// input recording (ROM.N.mnr). --play REC.mnr plays a recording.

namespace {

class Sdl {
public:
    Sdl() {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) != 0) throw std::runtime_error(SDL_GetError());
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
    std::optional<std::string> debugSnapshot; // PPM of the debugger panels at --exit-after.
    std::optional<std::string> play;          // Recording (.mnr) to play from the start.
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
        } else if (arg == "--play" && i + 1 < argc) {
            options.play = std::string(argv[++i]);
        } else if (arg == "--debug-snapshot" && i + 1 < argc) {
            options.debugSnapshot = std::string(argv[++i]);
        } else if (arg == "--exit-after" && i + 1 < argc) {
            options.exitAfter = std::stoull(argv[++i]);
            if (options.exitAfter == 0) throw std::invalid_argument("--exit-after needs a positive count");
        } else if (!arg.starts_with("--") && !options.rom) {
            options.rom = std::string(arg);
        } else {
            throw std::invalid_argument("usage: matnes [ROM.nes] [--region 60hz|pal|profile] [--play REC.mnr] "
                                        "[--exit-after N] [--debug-snapshot OUT.ppm]");
        }
    }
    return options;
}

// The debugger window: a software SDL_Renderer showing one composed image.
class DebugWindow {
public:
    static constexpr int width = 1088, height = 800;
    DebugWindow()
        : _window(SDL_CreateWindow("matnes – debugger", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, width, height,
                                   SDL_WINDOW_RESIZABLE),
                  SDL_DestroyWindow),
          _renderer(_window ? SDL_CreateRenderer(_window.get(), -1, SDL_RENDERER_SOFTWARE) : nullptr,
                    SDL_DestroyRenderer),
          _texture(_renderer ? SDL_CreateTexture(_renderer.get(), SDL_PIXELFORMAT_ABGR8888,
                                                 SDL_TEXTUREACCESS_STREAMING, width, height)
                             : nullptr,
                   SDL_DestroyTexture) {
        if (!_texture) throw std::runtime_error(SDL_GetError());
    }
    Uint32 id() const { return SDL_GetWindowID(_window.get()); }
    void show(const matnes::debugview::Image &image) {
        SDL_UpdateTexture(_texture.get(), nullptr, image.rgba.data(), image.width * 4);
        SDL_RenderClear(_renderer.get());
        SDL_RenderCopy(_renderer.get(), _texture.get(), nullptr, nullptr);
        SDL_RenderPresent(_renderer.get());
    }
private:
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> _window;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> _renderer;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> _texture;
};

void blit(matnes::debugview::Image &to, const matnes::debugview::Image &from, int x, int y, int scale) {
    for (int row = 0; row < from.height * scale; ++row) {
        for (int column = 0; column < from.width * scale; ++column) {
            const auto o = static_cast<std::size_t>(((row / scale) * from.width + column / scale) * 4);
            to.put(x + column, y + row, {from.rgba[o], from.rgba[o + 1], from.rgba[o + 2], 255});
        }
    }
}

// Read-only composition of every panel; never clocks the machine.
matnes::debugview::Image composeDebug(matnes::EmulatorSession &session, const std::string &note) {
    namespace dv = matnes::debugview;
    dv::Image image(DebugWindow::width, DebugWindow::height);
    const matnes::ScreenFrames::Pixel white{230, 230, 230, 255}, yellow{255, 220, 90, 255}, cyan{120, 220, 255, 255};
    const matnes::Machine *machine = session.machine();
    if (!machine) {
        dv::drawText(image, 8, 8, "NO MACHINE", white);
        return image;
    }
    const auto &ppu = dynamic_cast<const matnes::NesPpu &>(machine->ppuClock());
    int y = 8;
    const auto section = [&](const std::string &title, const std::string &text, const matnes::ScreenFrames::Pixel &c) {
        dv::drawText(image, 8, y, title, yellow);
        y += 10;
        dv::drawText(image, 8, y, text, c);
        y += 8 * static_cast<int>(std::count(text.begin(), text.end(), '\n') + 1) + 6;
    };
    section(std::string("CPU") + (session.paused() ? "  (PAUSED)" : ""), dv::cpuText(*machine), white);
    section("PPU", dv::ppuText(ppu), white);
    std::string mapper = dv::mapperText(*machine);
    for (const char *key : {" CHR", " CIRAM", " IRQ"}) {
        if (const auto at = mapper.find(key); at != std::string::npos) mapper[at] = '\n';
    }
    section("MAPPER", mapper, white);
    section("APU", dv::apuText(*machine), white);
    const auto ram = dv::readRam(*machine);
    section("RAM $0000-$01FF ([..] CHANGED SINCE LAST PICTURE)", dv::ramText(ram, &session.previousRam(), 0, 512),
            cyan);
    std::string results;
    const auto &search = session.ramSearch();
    std::size_t shown = 0;
    for (uint16_t address : search.candidates()) {
        if (++shown > 24) break;
        char line[16];
        std::snprintf(line, sizeof line, "%04X=%02X  ", address, ram[address]);
        results += line;
        if (shown % 6 == 0) results += '\n';
    }
    section("RAM SEARCH: " + std::to_string(search.candidates().size()) + " CANDIDATES " + note, results, white);
    std::string port = session.debugPortText();
    if (port.size() > 240) port = port.substr(port.size() - 240);
    section("DEBUG PORT $401B", port, white);

    // OAM in four columns of 16 sprites.
    dv::drawText(image, 8, y, "OAM (INDEX: Y TILE ATTR X)", yellow);
    y += 10;
    const std::string oam = dv::oamText(ppu);
    for (int column = 0; column < 4; ++column) {
        const std::size_t begin = static_cast<std::size_t>(column * 16 * 20);
        dv::drawText(image, 8 + column * 132, y, oam.substr(begin, 16 * 20), white);
    }

    const int right = 560;
    dv::drawText(image, right, 8, "PALETTE", yellow);
    blit(image, dv::paletteSwatches(ppu, 16), right, 18, 1);
    dv::drawText(image, right, 58, "PATTERN TABLES (PALETTE 0)", yellow);
    blit(image, dv::patternTables(ppu, 0), right, 68, 2);
    dv::drawText(image, right, 332, "NAMETABLES (RED = SCROLL WINDOW)", yellow);
    blit(image, dv::nametables(ppu), right, 342, 1);
    return image;
}

// E4: SDL audio in queue mode, fed from the main loop after each advance().
// It only consumes PCM; emulation never waits for the audio device.
class AudioOut {
public:
    static constexpr unsigned rate = 48000;
    static constexpr std::size_t target = rate / 20; // ~50 ms queued.
    AudioOut() {
        SDL_AudioSpec want{};
        want.freq = rate;
        want.format = AUDIO_F32SYS;
        want.channels = 1;
        want.samples = 512;
        _device = SDL_OpenAudioDevice(nullptr, 0, &want, &_have, 0);
        if (_device == 0) {
            std::fprintf(stderr, "matnes: no audio (%s)\n", SDL_GetError());
            return;
        }
        SDL_PauseAudioDevice(_device, 0);
    }
    ~AudioOut() {
        if (_device) SDL_CloseAudioDevice(_device);
    }
    bool open() const { return _device != 0; }
    void feed(matnes::EmulatorSession &session) {
        if (!_device) {
            std::vector<float> discard(session.audioAvailable());
            session.readAudio(discard);
            return;
        }
        std::size_t queued = SDL_GetQueuedAudioSize(_device) / sizeof(float);
        if (queued == 0 && _started) ++_starved;
        if (queued < target / 4) {
            // Start or recover with silence up to the target latency; the
            // +-0.5 % speed follower then only has to hold the level.
            const std::vector<float> silence(target - queued, 0.0f);
            SDL_QueueAudio(_device, silence.data(), static_cast<Uint32>(silence.size() * sizeof(float)));
            queued = target;
        }
        session.setAudioBacklog(queued + session.audioAvailable(), target);
        _buffer.resize(session.audioAvailable());
        if (_buffer.empty()) return;
        session.readAudio(_buffer);
        SDL_QueueAudio(_device, _buffer.data(), static_cast<Uint32>(_buffer.size() * sizeof(float)));
        _started = true;
    }
    void clear() {
        if (_device) SDL_ClearQueuedAudio(_device);
        _started = false;
    }
    uint64_t starved() const { return _starved; }
private:
    SDL_AudioDeviceID _device = 0;
    SDL_AudioSpec _have{};
    std::vector<float> _buffer;
    bool _started = false;
    uint64_t _starved = 0;
};

void reportAudio(const matnes::EmulatorSession &session, const AudioOut &out) {
    if (const auto *pcm = session.audio()) {
        std::fprintf(stderr, "matnes: audio %u Hz device=%s produced=%llu peak=%.3f rate-adjust=%.4f overflows=%llu "
                             "device-starved=%llu\n",
                     pcm->sampleRate(), out.open() ? "open" : "none",
                     static_cast<unsigned long long>(pcm->samplesProduced()), static_cast<double>(pcm->peak()),
                     pcm->rateAdjust(), static_cast<unsigned long long>(pcm->ring().overflows()),
                     static_cast<unsigned long long>(out.starved()));
    }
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
        if (options.play) {
            std::ifstream in(*options.play);
            if (!in) throw std::runtime_error("cannot open " + *options.play);
            if (!session.play(matnes::parseRecording(in))) throw std::runtime_error(session.error());
        }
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
    AudioOut audioOut;
    session.setAudioRate(AudioOut::rate);
    std::unique_ptr<DebugWindow> debugWindow;
    if (options.debugSnapshot) session.setDebugging(true);
    std::string searchNote;
    double lastDebug = 0;
    bool debugDirty = false;
    int slot = 1;
    int recordings = 0;
    bool rewinding = false;
    double lastRewind = 0;
    const auto slotPath = [&](int n) { return *options.rom + ".slot" + std::to_string(n) + ".mnss"; };
    const auto setTitle = [&](const std::string &note) {
        std::string text = title + "  [slot " + std::to_string(slot) + "]";
        if (session.recording()) text += "  REC";
        if (session.playing()) text += "  PLAY";
        if (!note.empty()) text += "  " + note;
        SDL_SetWindowTitle(window.get(), text.c_str());
    };
    const auto saveSlot = [&] {
        if (!session.saveSlot(slot)) return setTitle("save failed: " + session.error());
        std::ofstream out(slotPath(slot), std::ios::binary | std::ios::trunc);
        out << *session.slotState(slot);
        setTitle(out ? "saved" : "saved (file not written)");
    };
    const auto loadSlot = [&] {
        bool ok = session.hasSlot(slot) ? session.loadSlot(slot) : false;
        if (!session.hasSlot(slot)) {
            std::ifstream in(slotPath(slot), std::ios::binary);
            if (in) ok = session.importSlot(slot, std::string{std::istreambuf_iterator<char>(in), {}});
        }
        keys = 0;
        audioOut.clear();
        setTitle(ok ? "loaded" : "nothing to load in this slot");
    };
    const auto toggleRecording = [&] {
        if (!session.recording()) {
            setTitle(session.startRecording() ? "" : "recording failed: " + session.error());
            return;
        }
        const auto text = session.stopRecording();
        const std::string path = *options.rom + "." + std::to_string(++recordings) + ".mnr";
        std::ofstream out(path);
        out << *text;
        std::fprintf(stderr, "matnes: wrote %s\n", path.c_str());
        setTitle(out ? "recording saved" : "recording NOT saved");
    };
    const auto filterRam = [&](matnes::debugview::RamSearch::Filter filter, const char *name) {
        if (!session.machine()) return;
        session.ramSearch().filter(matnes::debugview::readRam(*session.machine()), filter);
        searchNote = std::string("(LAST: ") + name + ")";
        debugDirty = true;
    };

    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_QUIT: reportAudio(session, audioOut); return 0;
            case SDL_KEYDOWN:
                if (event.key.keysym.sym == SDLK_ESCAPE) return 0;
                if (event.key.repeat) break;
                if (event.key.keysym.sym == SDLK_p || event.key.keysym.sym == SDLK_F2) {
                    session.setPaused(!session.paused());
                    audioOut.clear();
                    debugDirty = true;
                }
                if (event.key.keysym.sym == SDLK_r) session.reset();
                if (event.key.keysym.sym == SDLK_F1) {
                    if (debugWindow) {
                        debugWindow.reset();
                    } else {
                        debugWindow = std::make_unique<DebugWindow>();
                        debugDirty = true;
                    }
                    session.setDebugging(debugWindow != nullptr);
                }
                if (event.key.keysym.sym == SDLK_F3 && session.loaded()) {
                    session.setPaused(true);
                    session.stepInstruction();
                    debugDirty = true;
                }
                if (event.key.keysym.sym == SDLK_F4 && session.loaded()) {
                    session.setPaused(true);
                    session.stepPicture();
                    debugDirty = true;
                }
                if (event.key.keysym.sym == SDLK_F6 && session.machine()) {
                    session.ramSearch().start(matnes::debugview::readRam(*session.machine()));
                    searchNote = "(NEW)";
                    debugDirty = true;
                }
                if (event.key.keysym.sym == SDLK_F7) filterRam(matnes::debugview::RamSearch::Filter::Increased, "INCREASED");
                if (event.key.keysym.sym == SDLK_F8) filterRam(matnes::debugview::RamSearch::Filter::Decreased, "DECREASED");
                if (event.key.keysym.sym == SDLK_F10) {
                    if (event.key.keysym.mod & KMOD_SHIFT) {
                        filterRam(matnes::debugview::RamSearch::Filter::Changed, "CHANGED");
                    } else {
                        filterRam(matnes::debugview::RamSearch::Filter::Unchanged, "UNCHANGED");
                    }
                }
                if (event.key.keysym.sym == SDLK_F11 && session.machine()) {
                    auto &search = session.ramSearch();
                    if (event.key.keysym.mod & KMOD_SHIFT) {
                        const auto locks = search.locks();
                        for (const auto &lock : locks) search.unlock(lock.first);
                        searchNote = "(UNLOCKED)";
                    } else if (search.candidates().size() <= 16) {
                        for (uint16_t address : search.candidates()) {
                            search.lock(address, session.machine()->peek(address).value_or(0));
                        }
                        searchNote = "(LOCKED " + std::to_string(search.candidates().size()) + ")";
                    } else {
                        searchNote = "(TOO MANY TO LOCK)";
                    }
                    debugDirty = true;
                }
                if (session.loaded() && options.rom) {
                    const SDL_Keycode key = event.key.keysym.sym;
                    if (key >= SDLK_0 && key <= SDLK_9) {
                        slot = key - SDLK_0;
                        setTitle("");
                    }
                    if (key == SDLK_F5) saveSlot();
                    if (key == SDLK_F9) loadSlot();
                    if (key == SDLK_F12) toggleRecording();
                    if (key == SDLK_TAB) rewinding = true;
                }
                keys |= keyButton(event.key.keysym.sym);
                break;
            case SDL_KEYUP:
                keys &= static_cast<uint8_t>(~keyButton(event.key.keysym.sym));
                if (event.key.keysym.sym == SDLK_TAB) rewinding = false;
                break;
            case SDL_WINDOWEVENT:
                if (debugWindow && event.window.windowID == debugWindow->id()) {
                    if (event.window.event == SDL_WINDOWEVENT_CLOSE) {
                        debugWindow.reset();
                        session.setDebugging(false);
                    }
                    break;
                }
                if (event.window.event == SDL_WINDOWEVENT_CLOSE) return 0;
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    keys = 0; // No stuck buttons.
                    rewinding = false;
                }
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
            if (rewinding) {
                // Hold Tab: step back one saved state about six times a second.
                if (seconds() - lastRewind > 0.16) {
                    lastRewind = seconds();
                    setTitle(session.rewindStep() ? "rewind" : "no older state");
                    audioOut.clear();
                }
            } else {
                session.advance(seconds()); // Emulate first, then present the newest whole picture.
            }
            if (!session.loaded()) throw std::runtime_error("emulation stopped: " + session.error());
            audioOut.feed(session);
            if (options.exitAfter != 0 && session.pictureNumber() >= options.exitAfter) {
                const auto byte = [&](uint16_t address) { return session.machine()->peek(address).value_or(0); };
                std::printf("pictures=%llu $0010=%02X %02X %02X %02X $6000=%02X\n",
                            static_cast<unsigned long long>(session.pictureNumber()), byte(0x10), byte(0x11),
                            byte(0x12), byte(0x13), byte(0x6000));
                reportAudio(session, audioOut);
                if (options.debugSnapshot) {
                    const auto image = composeDebug(session, "");
                    std::ofstream out(*options.debugSnapshot, std::ios::binary);
                    out << "P6\n" << image.width << ' ' << image.height << "\n255\n";
                    for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
                        out.write(reinterpret_cast<const char *>(&image.rgba[i]), 3);
                    }
                }
                return 0;
            }
        } else {
            pattern.advance(matnes::ScreenTestPattern::Clock::now());
        }
        if (debugWindow && session.loaded() && (debugDirty || (!session.paused() && seconds() - lastDebug > 0.25))) {
            lastDebug = seconds();
            debugDirty = false;
            debugWindow->show(composeDebug(session, searchNote));
            SDL_GL_MakeCurrent(window.get(), context.get());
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
