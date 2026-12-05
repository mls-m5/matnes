#include "debug_view.h"
#include "emulator_session.h"
#include "frontend_menu.h"
#include "input_config.h"
#include "audio_devices.h"
#include "battery_saver.h"
#include "display_modes.h"
#include "launcher.h"
#include "rom_file.h"
#include "matnes_version.h"
#include "nes_ppu.h"
#include "screen_renderer.h"
#include "level_map.h"
#include "sprite_dump.h"

#include <SDL.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <sstream>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef __linux__
#include <unistd.h>
#endif

// matnes [ROM.nes|ROM.zip|PACK.zip/ENTRY.nes] [options]; matnes --help lists them (printHelp()).
// MATNES_GLES=2 forces an OpenGL ES 2.0 context (otherwise ES 3.0, falling back to 2.0).
// --exit-after quits after N emulated pictures and prints the picture count,
// RAM $0010..0013 and $6000 (smoke tests through the real frontend loop).
// Without a ROM the window shows the scrolling screen test pattern.
// Keys (player 1 defaults, rebindable in the menu): W/A/S/D or arrows, K = A,
// J = B, Backspace/Right Shift = Select, Enter = Start; player 2 on the keypad.
// Escape opens the pause menu (buttons, mode, slots, fullscreen, scaling,
// version); on a controller Select+Start or Guide. P = pause, R = reset,
// F or Alt+Enter = fullscreen (mouse pointer hidden), L = sprite limit
// (off by default: all sprites drawn; --sprite-limit on|off, per game).
// Latency (LAT): input is read just before each picture, at most one picture
// is queued (glFinish after the swap), run-ahead 0-2 (menu, --run-ahead) and a
// 25 ms audio mode; the menu shows the measured input-to-screen time. Every USB
// controller works: known ones with SDL's standard layout, others through raw
// joystick bindings; the first two go to players 1 and 2, with hotplug.
// Debugger (DBG2): F1 opens/closes the debug window; F2 pause/continue,
// F3 one instruction, F4 one picture. RAM search: F6 new search, F7 increased,
// F8 decreased, F10 unchanged, Shift+F10 changed; F11 locks the candidates
// (at most 16) at their current values, Shift+F11 unlocks all.
// States (ST3): 0-9 choose the slot, F5 save, F9 load (also kept as
// ROM.slotN.mnss next to the ROM), hold Tab to rewind, F12 start/stop an
// input recording (ROM.N.mnr). --play REC.mnr plays a recording.
// Graphics analysis: Shift+F12 toggles the sprite dump (ROM.sprites/),
// Ctrl+F12 the level map (ROM.map-NNN.png).
// Console (PI4): matnes --console [ROM-DIR...] starts fullscreen in a ROM list
// (~/roms, USB sticks under /media/$USER and /mnt by default) driven by the
// controller, with rescan and a confirmed shut down (MATNES_SHUTDOWN_COMMAND,
// default "systemctl poweroff"); QUIT in the pause menu returns to the list.
// Speed (F): the default comes from the board profile (Batman Europe: NTSC
// machine 60 Hz, Mr. Gimmick: PAL locked). M cycles 60 Hz / PAL locked /
// exact PAL 50 Hz and restarts the game; the choice
// is remembered per game (region-choices.txt). The title shows machine,
// measured display rate and speed factor; timings are printed on exit.

namespace {

class Sdl {
public:
    Sdl() {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) != 0) throw std::runtime_error(SDL_GetError());
        warnIfInputUnreadable();
    }
    ~Sdl() { SDL_Quit(); }

private:
    // Without a desktop (kmsdrm) SDL reads keyboards and pads straight from
    // /dev/input, which needs the "input" group. Ubuntu desktops do not put
    // users in it, so the game would start without any input: say why.
    static void warnIfInputUnreadable() {
#ifdef __linux__
        const char *driver = SDL_GetCurrentVideoDriver();
        if (!driver || std::string_view(driver) != "KMSDRM") return;
        std::error_code error;
        bool found = false;
        for (const auto &entry : std::filesystem::directory_iterator("/dev/input", error)) {
            if (entry.path().filename().string().rfind("event", 0) != 0) continue;
            found = true;
            if (::access(entry.path().c_str(), R_OK) == 0) return;
        }
        if (found) {
            std::fprintf(stderr, "matnes: warning: cannot read /dev/input/event*, so keyboards and controllers will not work "
                                 "without a desktop. Fix: sudo usermod -aG input $USER, then log out and in again.\n");
        }
#endif
    }
};

void setAttribute(SDL_GLattr attribute, int value) {
    if (SDL_GL_SetAttribute(attribute, value) != 0) throw std::runtime_error(SDL_GetError());
}

// ---- Input: keyboard and controllers -> NES button masks ----------------

uint8_t keyboardButtons(const matnes::input::PlayerBindings &player) {
    const Uint8 *state = SDL_GetKeyboardState(nullptr);
    uint8_t mask = 0;
    for (unsigned i = 0; i < 8; ++i) {
        for (const int32_t key : {player.keys[i], player.altKeys[i]}) {
            if (key == 0) continue;
            const SDL_Scancode code = SDL_GetScancodeFromKey(static_cast<SDL_Keycode>(key));
            if (code != SDL_SCANCODE_UNKNOWN && state[code]) mask = static_cast<uint8_t>(mask | (1u << i));
        }
    }
    return mask;
}

// One connected controller: a known game controller or a raw joystick.
struct Controller {
    SDL_GameController *game = nullptr;
    SDL_Joystick *joystick = nullptr;
    SDL_JoystickID id = -1;
};

uint8_t standardButtons(SDL_GameController *pad) {
    using namespace matnes::button;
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

bool padInputHeld(SDL_Joystick *joystick, const matnes::input::PadInput &input) {
    using K = matnes::input::PadInput::Kind;
    switch (input.kind) {
    case K::Button: return SDL_JoystickGetButton(joystick, input.index) != 0;
    case K::Hat: return (SDL_JoystickGetHat(joystick, input.index) & input.value) != 0;
    case K::AxisPlus: return SDL_JoystickGetAxis(joystick, input.index) > 16000;
    case K::AxisMinus: return SDL_JoystickGetAxis(joystick, input.index) < -16000;
    default: return false;
    }
}

uint8_t controllerButtons(const Controller &controller, const matnes::input::PlayerBindings &player) {
    if (controller.game && !player.padCustom) return standardButtons(controller.game);
    uint8_t mask = 0;
    for (unsigned i = 0; i < 8; ++i) {
        if (padInputHeld(controller.joystick, player.pad[i])) mask = static_cast<uint8_t>(mask | (1u << i));
    }
    // Unknown joysticks without a hat: the first stick moves too.
    if (!controller.game && SDL_JoystickNumHats(controller.joystick) == 0 && !player.padCustom &&
        SDL_JoystickNumAxes(controller.joystick) >= 2) {
        const auto x = SDL_JoystickGetAxis(controller.joystick, 0), y = SDL_JoystickGetAxis(controller.joystick, 1);
        if (y < -16000) mask |= matnes::button::up;
        if (y > 16000) mask |= matnes::button::down;
        if (x < -16000) mask |= matnes::button::left;
        if (x > 16000) mask |= matnes::button::right;
    }
    return mask;
}

const char *modeName(matnes::RegionMode mode) { return matnes::regionModeName(mode); }
std::optional<matnes::RegionMode> parseMode(std::string_view value) {
    if (value == "auto") return matnes::RegionMode::Auto;
    if (value == "pal-locked") return matnes::RegionMode::PalLocked;
    if (value == "60hz" || value == "ntsc") return matnes::RegionMode::Hz60;
    if (value == "pal") return matnes::RegionMode::Pal50;
    if (value == "profile") return matnes::RegionMode::Profile;
    return std::nullopt;
}

struct Options {
    std::optional<std::string> rom;
    std::optional<matnes::RegionMode> region; // Explicit choice; otherwise saved per game, else 60 Hz.
    uint64_t exitAfter = 0;
    std::optional<std::string> debugSnapshot; // PPM of the debugger panels at --exit-after.
    std::optional<std::string> screenSnapshot; // PPM of the GL-drawn window at --exit-after (PI2 tests).
    std::optional<std::string> menuSnapshot;  // PPM of the pause menu at --exit-after.
    std::optional<std::string> launcherSnapshot; // PPM of the console ROM list, then exit.
    std::optional<bool> spriteLimit;          // --sprite-limit on|off (saved per game).
    std::optional<int> runAhead;              // --run-ahead 0|1|2 (saved).
    bool console = false;                     // --console: fullscreen ROM list (PI4).
    std::vector<std::string> romDirectories;  // --console DIR...: where to look for ROMs.
    std::optional<std::string> play;          // Recording (.mnr) to play from the start.
    std::optional<matnes::BoardType> board;   // --board fme7|5b for an unknown mapper 69 dump.
    std::optional<std::string> displayMode;   // --display-mode auto|desktop|WxH@Hz (saved).
    std::optional<std::string> blend;         // --blend auto|on|off (saved).
    std::optional<matnes::PixelMode> pixels;  // --pixels sharp|rounded|smooth (saved).
    std::optional<std::string> audioDriver;   // --audio-driver: SDL_AUDIODRIVER.
    std::optional<std::string> audioDevice;   // --audio-device: AUDIODEV.
    std::optional<std::string> videoDriver;   // --video-driver: SDL_VIDEODRIVER.
    bool help = false;
};

constexpr const char *shortUsage =
    "usage: matnes [ROM.nes|ROM.zip] | --console [ROM-DIR...]  [options]   (matnes --help lists them)";

void printHelp() {
    std::printf(R"(matnes %s - NES emulator

Usage:
  matnes [ROM.nes | ROM.zip | PACK.zip/ENTRY.nes] [options]
  matnes --console [ROM-DIR...] [options]     fullscreen ROM list (TV / Raspberry Pi)
  matnes --help | --version

Without a ROM the window shows a test pattern; --console opens a ROM list.

Game options (saved per game when changed in the pause menu):
  --region auto|60hz|pal-locked|pal|profile
                         machine and speed: 60hz = NTSC machine at 60 Hz,
                         pal-locked = PAL machine at the display's rate,
                         pal = exact PAL 50 Hz (default: auto, from the ROM)
  --board fme7|5b        board for an unknown mapper 69 dump
  --sprite-limit on|off  hardware 8-sprites-per-line limit (default off)
  --play REC.mnr         play an input recording from the start

Display and latency (saved):
  --display-mode auto|desktop|WxH@Hz
                         screen mode for fullscreen / console, e.g. 1920x1080@60
  --blend auto|on|off    mix the last two pictures (auto: only on slow displays)
  --pixels sharp|rounded|smooth
                         pixel smoothing: sharp (default), rounded (MMPX),
                         smooth (2xBR); scaled once per picture at 2x
  --run-ahead 0|1|2      hide 0-2 pictures of the game's own input lag

Audio and video backend (SDL):
  --audio-driver NAME    alsa, pulseaudio, pipewire, ... (sets SDL_AUDIODRIVER)
  --audio-device NAME    ALSA device, e.g. hw:1,0 or default (sets AUDIODEV);
                         wins over AUDIO OUT in the pause menu (saved per computer)
  --video-driver NAME    x11, wayland, kmsdrm, ... (sets SDL_VIDEODRIVER);
                         without a desktop SDL uses kmsdrm by itself

Keys (player 1, rebindable in the pause menu):
  W A S D / arrows  d-pad      K = A   J = B   Enter = Start   Backspace = Select
  Player 2 on the keypad. Controllers work as plugged in (first two = players 1-2).
  Escape            pause menu (on a controller: Select+Start or Guide)
  P  pause          R  reset          F or Alt+Enter  fullscreen
  M  region mode    L  sprite limit
  0-9 choose slot   F5 save state     F9 load state   hold Tab  rewind
  F12 start/stop an input recording
  Shift+F12 sprite dump on/off: every new sprite composite as PNG + JSON
            in ROM.sprites/ next to the ROM (see docs/graphics-dumps.md)
  Ctrl+F12  level map on/off: the background pasted along the scroll,
            one ROM.map-NNN.png per connected section
  F1 debugger window; F2 pause, F3 one instruction, F4 one picture,
  F6-F11 RAM search (F6 new, F7 up, F8 down, F10 same, F11 lock)

Environment:
  MATNES_CONFIG_DIR      settings folder (default ~/.config/matnes)
  SDL_AUDIODRIVER, AUDIODEV, SDL_VIDEODRIVER   as the options above
  MATNES_GLES=2          force an OpenGL ES 2.0 context

Test options: --exit-after N, --debug-snapshot / --menu-snapshot /
  --screen-snapshot / --launcher-snapshot OUT.ppm
)",
                matnes::version);
}

// Before SDL_Init: SDL reads these from the environment.
void setEnvironment(const char *name, const std::string &value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

Options parse(int argc, char **argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--board" && i + 1 < argc) {
            const std::string_view value(argv[++i]);
            options.board = matnes::parseBoardType(value);
            if (!options.board || (*options.board != matnes::BoardType::Fme7 && *options.board != matnes::BoardType::Sunsoft5b)) {
                throw std::invalid_argument("--board must be fme7 or 5b (for mapper 69 dumps that are not known)");
            }
        } else if (arg == "--region" && i + 1 < argc) {
            options.region = parseMode(argv[++i]);
            if (!options.region) throw std::invalid_argument("--region must be auto, 60hz, pal-locked, pal or profile");
        } else if (arg == "--play" && i + 1 < argc) {
            options.play = std::string(argv[++i]);
        } else if (arg == "--console") {
            options.console = true;
        } else if (arg == "--run-ahead" && i + 1 < argc) {
            const std::string_view value(argv[++i]);
            if (value != "0" && value != "1" && value != "2") throw std::invalid_argument("--run-ahead must be 0, 1 or 2");
            options.runAhead = value[0] - '0';
        } else if (arg == "--sprite-limit" && i + 1 < argc) {
            const std::string_view value(argv[++i]);
            if (value != "on" && value != "off") throw std::invalid_argument("--sprite-limit must be on or off");
            options.spriteLimit = value == "on";
        } else if (arg == "--display-mode" && i + 1 < argc) {
            const std::string value(argv[++i]);
            if (value != "auto" && value != "desktop" && !matnes::display::parse(value)) {
                throw std::invalid_argument("--display-mode must be auto, desktop or WIDTHxHEIGHT@HZ, e.g. 1920x1080@60");
            }
            options.displayMode = value;
        } else if (arg == "--blend" && i + 1 < argc) {
            const std::string value(argv[++i]);
            if (value != "auto" && value != "on" && value != "off") throw std::invalid_argument("--blend must be auto, on or off");
            options.blend = value;
        } else if (arg == "--pixels" && i + 1 < argc) {
            options.pixels = matnes::parsePixelMode(argv[++i]);
            if (!options.pixels) throw std::invalid_argument("--pixels must be sharp, rounded or smooth");
        } else if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else if (arg == "--audio-driver" && i + 1 < argc) {
            options.audioDriver = std::string(argv[++i]);
        } else if (arg == "--audio-device" && i + 1 < argc) {
            options.audioDevice = std::string(argv[++i]);
        } else if (arg == "--video-driver" && i + 1 < argc) {
            options.videoDriver = std::string(argv[++i]);
        } else if (arg == "--launcher-snapshot" && i + 1 < argc) {
            options.launcherSnapshot = std::string(argv[++i]);
        } else if (arg == "--menu-snapshot" && i + 1 < argc) {
            options.menuSnapshot = std::string(argv[++i]);
        } else if (arg == "--debug-snapshot" && i + 1 < argc) {
            options.debugSnapshot = std::string(argv[++i]);
        } else if (arg == "--screen-snapshot" && i + 1 < argc) {
            options.screenSnapshot = std::string(argv[++i]);
        } else if (arg == "--exit-after" && i + 1 < argc) {
            options.exitAfter = std::stoull(argv[++i]);
            if (options.exitAfter == 0) throw std::invalid_argument("--exit-after needs a positive count");
        } else if (!arg.starts_with("--") && options.console) {
            options.romDirectories.emplace_back(arg);
        } else if (!arg.starts_with("--") && !options.rom) {
            options.rom = std::string(arg);
        } else {
            throw std::invalid_argument("unknown option " + std::string(arg) + "\n" + shortUsage);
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
    dv::drawText(image, 8, DebugWindow::height - 10, std::string("MATNES ") + matnes::version, yellow);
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
// SDL queue-mode audio. The queue report (SDL_GetQueuedAudioSize) misses
// what the driver already holds: an ALSA ring with SDL2, and also SDL3's
// device buffer under sdl2-compat. audio::OutputPacer keeps its own
// estimate from the time elapsed, so silence is queued only at start and
// after a real underrun, a stall's burst is cleared, and the rate follower
// sees an honest backlog.
class AudioOut {
public:
    static constexpr unsigned rate = 48000;
    void setLowLatency(bool low) { _pacer.setTarget(low ? rate / 40 : rate / 20); } // 25 or 50 ms queued.
    AudioOut() = default;
    AudioOut(const AudioOut &) = delete;
    AudioOut &operator=(const AudioOut &) = delete;
    // (Re)opens SDL's default device (nullptr) or the named one; on failure
    // there is no device (sound is dropped) and error() says why.
    bool reopen(const char *name) {
        if (_device) SDL_CloseAudioDevice(_device);
        _device = 0;
        _pacer.reset();
        // SDL3 / sdl2-compat take the device buffer from this hint; SDL2
        // uses want.samples and ignores the hint.
        SDL_SetHint("SDL_AUDIO_DEVICE_SAMPLE_FRAMES", "512");
        SDL_AudioSpec want{};
        want.freq = rate;
        want.format = AUDIO_F32SYS;
        want.channels = 1;
        want.samples = 512;
        _device = SDL_OpenAudioDevice(name, 0, &want, &_have, 0);
        if (_device == 0) {
            _error = SDL_GetError();
            std::fprintf(stderr, "matnes: no audio on %s (%s)\n", name ? name : "the default device", _error.c_str());
            return false;
        }
        // The device side holds about two buffers beyond the queue.
        _pacer = matnes::audio::OutputPacer(rate, _pacer.target(), 2u * _have.samples);
        SDL_PauseAudioDevice(_device, 0);
        return true;
    }
    const std::string &error() const { return _error; }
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
        const double now = static_cast<double>(SDL_GetPerformanceCounter()) / static_cast<double>(SDL_GetPerformanceFrequency());
        const std::size_t reported = SDL_GetQueuedAudioSize(_device) / sizeof(float);
        const auto step = _pacer.before(reported, now);
        if (_trace && now - _lastTrace >= 1.0) {
            // MATNES_AUDIO_TRACE=1: once a second, what the device reports
            // against the pacer's estimate (for reports from real hardware).
            _lastTrace = now;
            std::fprintf(stderr, "matnes: audio trace t=%.1f reported=%zu estimate=%.0f follower=%.4f pads=%llu underruns=%llu clears=%llu\n",
                         now, reported, _pacer.estimate(now), session.audio() ? session.audio()->rateAdjust() : 1.0,
                         static_cast<unsigned long long>(_pacer.pads()), static_cast<unsigned long long>(_pacer.underruns()),
                         static_cast<unsigned long long>(_pacer.clears()));
        }
        if (step.clear) SDL_ClearQueuedAudio(_device);
        if (step.silence > 0) {
            const std::vector<float> silence(step.silence, 0.0f);
            SDL_QueueAudio(_device, silence.data(), static_cast<Uint32>(silence.size() * sizeof(float)));
            _pacer.queued(silence.size());
        }
        session.setAudioBacklog(step.backlog + session.audioAvailable(), _pacer.target());
        _buffer.resize(session.audioAvailable());
        if (_buffer.empty()) return;
        session.readAudio(_buffer);
        SDL_QueueAudio(_device, _buffer.data(), static_cast<Uint32>(_buffer.size() * sizeof(float)));
        _pacer.queued(_buffer.size());
    }
    void clear() {
        if (_device) SDL_ClearQueuedAudio(_device);
        _pacer.reset();
    }
    const matnes::audio::OutputPacer &pacer() const { return _pacer; }
    int deviceSamples() const { return _have.samples; }
private:
    SDL_AudioDeviceID _device = 0;
    SDL_AudioSpec _have{};
    std::vector<float> _buffer;
    std::string _error;
    matnes::audio::OutputPacer _pacer{rate, rate / 20};
    bool _trace = std::getenv("MATNES_AUDIO_TRACE") != nullptr;
    double _lastTrace = 0.0;
};

void reportAudio(const matnes::EmulatorSession &session, const AudioOut &out) {
    if (const auto *pcm = session.audio()) {
        std::fprintf(stderr, "matnes: audio %u Hz device=%s produced=%llu peak=%.3f rate-adjust=%.4f overflows=%llu\n",
                     pcm->sampleRate(), out.open() ? "open" : "none",
                     static_cast<unsigned long long>(pcm->samplesProduced()), static_cast<double>(pcm->peak()),
                     pcm->rateAdjust(), static_cast<unsigned long long>(pcm->ring().overflows()));
    }
    if (out.open()) {
        SDL_version linked;
        SDL_GetVersion(&linked);
        const auto &pacer = out.pacer();
        std::fprintf(stderr,
                     "matnes: audio output driver=%s sdl=%d.%d.%d device-buffer=%d backlog-estimate=%.0f target=%zu "
                     "pads=%llu underruns=%llu clears=%llu\n",
                     SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?", linked.major, linked.minor,
                     linked.patch, out.deviceSamples(), pacer.lastBacklog(), pacer.target(),
                     static_cast<unsigned long long>(pacer.pads()), static_cast<unsigned long long>(pacer.underruns()),
                     static_cast<unsigned long long>(pacer.clears()));
    }
}

// Roadmap F: "save the choice per game". One line per PRG+CHR CRC in
// $MATNES_CONFIG_DIR or $XDG_CONFIG_HOME/matnes or ~/.config/matnes.
std::filesystem::path configFile(const char *name) {
    if (const char *dir = std::getenv("MATNES_CONFIG_DIR")) return std::filesystem::path(dir) / name;
    if (const char *xdg = std::getenv("XDG_CONFIG_HOME")) return std::filesystem::path(xdg) / "matnes" / name;
    if (const char *home = std::getenv("HOME")) return std::filesystem::path(home) / ".config/matnes" / name;
    if (const char *appData = std::getenv("APPDATA")) return std::filesystem::path(appData) / "matnes" / name; // Windows.
    return name;
}
std::filesystem::path choicesPath() { return configFile("region-choices.txt"); }

// Button bindings (input.txt) and display settings (display.txt).
matnes::input::Bindings loadBindings() {
    std::ifstream in(configFile("input.txt"));
    return in ? matnes::input::parse(in) : matnes::input::defaults();
}
void saveText(const char *name, const std::string &text) {
    const auto path = configFile(name);
    std::error_code ignored;
    std::filesystem::create_directories(path.parent_path(), ignored);
    std::ofstream out(path, std::ios::trunc);
    out << text;
}
// Global display/latency settings (display.txt: "key value" lines).
struct DisplaySettings {
    bool integerScale = true;
    int runAhead = 0;
    bool lowLatencyAudio = false;
    std::string displayMode = "auto"; // Fullscreen mode: auto, desktop or WxH@Hz (this computer).
    std::string blend = "auto";       // auto, on, off.
    matnes::PixelMode pixels = matnes::PixelMode::Sharp; // Pixel smoothing (this computer).
    std::string audioOutput;          // SDL playback device name; empty = system default (this computer).
};
DisplaySettings loadDisplaySettings() {
    DisplaySettings settings;
    std::ifstream in(configFile("display.txt"));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto space = line.find(' ');
        if (space == std::string::npos) continue;
        const std::string key = line.substr(0, space), value = line.substr(space + 1);
        if (key == "audio-output") settings.audioOutput = value; // Device names contain spaces.
        if (key == "scale") settings.integerScale = value != "fill";
        if (key == "run-ahead") settings.runAhead = std::clamp(std::atoi(value.c_str()), 0, 2);
        if (key == "audio") settings.lowLatencyAudio = value == "low";
        if (key == "display-mode" && (value == "auto" || value == "desktop" || matnes::display::parse(value))) {
            settings.displayMode = value;
        }
        if (key == "blend" && (value == "auto" || value == "on" || value == "off")) settings.blend = value;
        if (key == "pixels") settings.pixels = matnes::parsePixelMode(value).value_or(matnes::PixelMode::Sharp);
    }
    return settings;
}
void saveDisplaySettings(const DisplaySettings &settings) {
    saveText("display.txt", std::string("scale ") + (settings.integerScale ? "integer" : "fill") + "\nrun-ahead " +
                                std::to_string(settings.runAhead) + "\naudio " +
                                (settings.lowLatencyAudio ? "low" : "normal") + "\ndisplay-mode " + settings.displayMode +
                                "\nblend " + settings.blend + "\npixels " + matnes::pixelModeName(settings.pixels) + "\n" +
                                (settings.audioOutput.empty() ? "" : "audio-output " + settings.audioOutput + "\n"));
}
std::map<std::string, std::string> readChoices() {
    std::map<std::string, std::string> choices;
    std::ifstream in(choicesPath());
    std::string crc, mode;
    while (in >> crc >> mode) choices[crc] = mode;
    return choices;
}
void saveChoice(const std::string &crc, matnes::RegionMode mode) {
    auto choices = readChoices();
    choices[crc] = modeName(mode);
    const auto path = choicesPath();
    std::error_code ignored;
    std::filesystem::create_directories(path.parent_path(), ignored);
    std::ofstream out(path, std::ios::trunc);
    for (const auto &[key, value] : choices) out << key << ' ' << value << '\n';
}
// Sprite limit per game (sprite-limits.txt: "CRC on|off"); default off.
std::map<std::string, std::string> readSpriteLimits() {
    std::map<std::string, std::string> limits;
    std::ifstream in(configFile("sprite-limits.txt"));
    std::string crc, value;
    while (in >> crc >> value) limits[crc] = value;
    return limits;
}
void saveSpriteLimit(const std::string &crc, bool hardware) {
    if (crc.empty()) return;
    auto limits = readSpriteLimits();
    limits[crc] = hardware ? "on" : "off";
    std::string text;
    for (const auto &[key, value] : limits) text += key + " " + value + "\n";
    saveText("sprite-limits.txt", text);
}

// Board and region chosen for unknown mapper 69 dumps, per PRG+CHR CRC:
// "CRC fme7 pal" lines in boards.txt.
std::map<std::string, matnes::ExplicitProfile> readBoards() {
    std::map<std::string, matnes::ExplicitProfile> boards;
    std::ifstream in(configFile("boards.txt"));
    std::string crc, board, region;
    while (in >> crc >> board >> region) {
        const auto type = matnes::parseBoardType(board);
        const auto machine = matnes::parseRegion(region);
        if (type && machine) boards[crc] = matnes::ExplicitProfile{*type, *machine, std::nullopt, std::nullopt};
    }
    return boards;
}
void saveBoard(const std::string &crc, const matnes::ExplicitProfile &profile) {
    auto boards = readBoards();
    boards[crc] = profile;
    std::string text;
    for (const auto &[key, value] : boards) {
        text += key + " " + matnes::boardTypeName(value.type) + " " +
                matnes::regionName(value.region.value_or(matnes::Region::Ntsc)) + "\n";
    }
    saveText("boards.txt", text);
}

// An unknown mapper 69 dump without a remembered or given board.
class BoardChoiceNeeded : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::string romCrc(const std::vector<uint8_t> &bytes) {
    std::istringstream in(std::string(bytes.begin(), bytes.end()), std::ios::binary);
    char text[9];
    std::snprintf(text, sizeof text, "%08X", matnes::prgChrCrc32(matnes::cartrige::loadRom(in)));
    return text;
}

double seconds() {
    return static_cast<double>(SDL_GetPerformanceCounter()) / static_cast<double>(SDL_GetPerformanceFrequency());
}

int run(const Options &options) {
    matnes::EmulatorSession session;
    std::vector<uint8_t> romBytes;
    std::string crc;
    matnes::RegionMode mode = matnes::RegionMode::Auto; // Board profile's presentation hint.
    std::string romPath;
    std::optional<matnes::ExplicitProfile> gameProfile; // Chosen board of an unknown mapper 69 dump.
    // Battery saves (.sav next to the ROM): read after each load, written when
    // the game changed its RAM - on unload, quit, the ROM list, and every 10 s.
    matnes::BatterySaver battery(session);
    const auto report = [](const std::string &message) {
        if (!message.empty()) std::fprintf(stderr, "matnes: %s\n", message.c_str());
    };
    // Graphics analysis, off by default: Shift+F12 sprite dump into ROM.sprites/,
    // Ctrl+F12 level map into ROM.map-NNN.png (docs/graphics-dumps.md).
    std::unique_ptr<matnes::SpriteDumper> spriteDump;
    std::unique_ptr<matnes::LevelMapper> levelMap;
    std::unique_ptr<matnes::PpuObserverPair> dumpPair;
    const auto attachDumps = [&] {
        auto previousPair = std::move(dumpPair); // Detached below before it goes.
        matnes::PpuObserver *observer = nullptr;
        if (spriteDump && levelMap) {
            dumpPair = std::make_unique<matnes::PpuObserverPair>(spriteDump.get(), levelMap.get());
            observer = dumpPair.get();
        } else if (spriteDump) {
            observer = spriteDump.get();
        } else if (levelMap) {
            observer = levelMap.get();
        }
        session.setPpuObserver(observer);
    };
    const auto stopSpriteDump = [&]() -> std::string {
        if (!spriteDump) return {};
        auto dump = std::move(spriteDump);
        attachDumps();
        const auto &stats = dump->stats();
        report("sprite dump off: " + std::to_string(stats.saved) + " new files in " + dump->folder().string() +
               (dump->error().empty() ? "" : "; " + dump->error()));
        return dump->error().empty() ? "sprite dump off, " + std::to_string(stats.saved) + " new files"
                                     : "sprite dump FAILED: " + dump->error();
    };
    const auto stopLevelMap = [&]() -> std::string {
        if (!levelMap) return {};
        auto map = std::move(levelMap);
        attachDumps();
        map->finish();
        report("level map off: " + std::to_string(map->sections().size()) + " sections" +
               (map->error().empty() ? "" : "; " + map->error()));
        return map->error().empty() ? "level map off, " + std::to_string(map->sections().size()) + " sections"
                                    : "level map FAILED: " + map->error();
    };
    struct FlushOnExit {
        std::function<void()> flush;
        ~FlushOnExit() {
            try {
                flush();
            } catch (...) {
                // Never throw from a destructor; the message was printed already.
            }
        }
    } flushOnExit{[&] {
        stopSpriteDump();
        stopLevelMap();
        report(battery.flush());
    }};
    // Loads a game; command-line choices (--region, --sprite-limit, --play)
    // apply to the first game only, later ones use what is saved per game.
    const auto loadGame = [&](const std::string &path, bool useFlags,
                              std::optional<matnes::ExplicitProfile> profile = std::nullopt) {
        // FILE.nes, FILE.zip or ARCHIVE.zip/ENTRY.nes: always the unpacked .nes,
        // so per-game choices and savestates use the same CRC either way.
        auto unpacked = matnes::romfile::readUnpacked(path);
        const std::string bytes = std::move(unpacked.bytes);
        session.setNameRegion(unpacked.nameRegion); // "(Europe)" etc. for headers without a region.
        report(battery.flush()); // The game that was running keeps its save.
        battery.detach();
        romBytes.assign(bytes.begin(), bytes.end());
        crc = romCrc(romBytes);
        // FME-7 or Sunsoft 5B, NTSC or PAL: chosen by the player for unknown
        // mapper 69 dumps (launcher, --board/--region) and remembered per game.
        if (!profile && matnes::romfile::needsBoardChoice(bytes)) {
            if (useFlags && options.board) {
                const auto chosenMode = options.region.value_or(matnes::RegionMode::Auto);
                if (chosenMode == matnes::RegionMode::Auto || chosenMode == matnes::RegionMode::Profile) {
                    throw std::invalid_argument("--board needs --region ntsc or pal");
                }
                const bool pal = chosenMode == matnes::RegionMode::Pal50 || chosenMode == matnes::RegionMode::PalLocked;
                profile = matnes::ExplicitProfile{*options.board, pal ? matnes::Region::Pal : matnes::Region::Ntsc,
                                                  std::nullopt, std::nullopt};
            } else if (const auto boards = readBoards(); boards.count(crc)) {
                profile = boards.at(crc);
            } else {
                throw BoardChoiceNeeded("unknown mapper 69 dump (PRG+CHR CRC32 " + crc +
                                        "): FME-7 and Sunsoft 5B share the mapper number and the file has no region. "
                                        "Choose them, e.g. matnes --board fme7 --region ntsc \"" + path +
                                        "\" (or --board 5b, --region pal); the choice is remembered for this game");
            }
        }
        if (profile) saveBoard(crc, *profile);
        gameProfile = profile;
        mode = matnes::RegionMode::Auto;
        const char *source = "default";
        if (useFlags && options.region) {
            mode = *options.region;
            saveChoice(crc, mode);
            source = "explicit, saved";
        } else if (const auto saved = readChoices(); saved.count(crc)) {
            mode = parseMode(saved.at(crc)).value_or(matnes::RegionMode::Hz60);
            source = "saved for this game";
        }
        if (profile) {
            std::istringstream input(bytes, std::ios::binary);
            if (!session.load(matnes::cartrige::loadRom(input), *profile)) throw std::runtime_error(session.error());
            std::fprintf(stderr, "matnes: board %s %s (chosen for this game)\n", matnes::boardTypeName(profile->type),
                         matnes::regionName(profile->region.value_or(matnes::Region::Ntsc)));
        } else if (!session.load(romBytes, mode)) {
            throw std::runtime_error(session.error());
        }
        std::fprintf(stderr, "matnes: mode %s (%s)\n", modeName(session.mode()), source);
        // Sprite limit: off (all sprites drawn) unless chosen for this game.
        bool hardwareLimit = false;
        if (useFlags && options.spriteLimit) {
            hardwareLimit = *options.spriteLimit;
            saveSpriteLimit(crc, hardwareLimit);
        } else if (const auto saved = readSpriteLimits(); saved.count(crc)) {
            hardwareLimit = saved.at(crc) == "on";
        }
        session.setSpriteLimit(hardwareLimit);
        mode = session.mode();
        stopSpriteDump(); // A dump belongs to one game.
        stopLevelMap();
        romPath = matnes::romfile::sideFileBase(path); // Slots and recordings go next to the ROM or zip.
        report(battery.attach(romPath, seconds()));
        if (useFlags && options.play) {
            std::ifstream in(*options.play);
            if (!in) throw std::runtime_error("cannot open " + *options.play);
            if (!session.play(matnes::parseRecording(in))) throw std::runtime_error(session.error());
        }
        std::fprintf(stderr, "matnes: %s (%.3f pictures/s)\n", session.description().c_str(),
                     session.picturesPerSecond());
    };
    if (options.rom) loadGame(*options.rom, true);

#ifdef _WIN32
    // Windows has no system OpenGL ES: SDL uses ANGLE's EGL, the same
    // libGLESv2 the renderer is linked against.
    SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
#endif
    const Sdl sdl;
    // PI2: OpenGL ES 3.0 where available, otherwise ES 2.0 (Pi Zero 2 W, older
    // drivers). MATNES_GLES=2 forces ES 2.0, e.g. to test that path.
    const char *forcedGles = std::getenv("MATNES_GLES");
    const bool onlyGles2 = forcedGles && std::string(forcedGles) == "2";
    setAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    setAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, onlyGles2 ? 2 : 3);
    setAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    setAttribute(SDL_GL_DOUBLEBUFFER, 1);
    std::string title = std::string("matnes ") + matnes::version + " – " +
                        (options.rom ? *options.rom : options.console ? "console" : "screen test");
    // Without a desktop (KMS/DRM) the window is the screen: fullscreen from the
    // start in the screen's current mode (cmdline video=, e.g. 1080p60). A
    // windowed KMSDRM window would make SDL switch the TV to the mode closest
    // to the window's size (768x720 -> 1024x768) when a game starts directly.
    const char *videoDriver = SDL_GetCurrentVideoDriver();
    const bool kmsdrmVideo = videoDriver && std::string_view(videoDriver) == "KMSDRM";
    const std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         3 * matnes::ScreenFrames::width, 3 * matnes::ScreenFrames::height,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                             (kmsdrmVideo ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0)),
        SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());
    std::unique_ptr<void, decltype(&SDL_GL_DeleteContext)> context(SDL_GL_CreateContext(window.get()),
                                                                   SDL_GL_DeleteContext);
    if (!context && !onlyGles2) {
        const std::string first = SDL_GetError();
        setAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
        context.reset(SDL_GL_CreateContext(window.get()));
        if (!context) throw std::runtime_error("No OpenGL ES 3.0 (" + first + ") or 2.0 context: " + SDL_GetError());
    }
    if (!context) throw std::runtime_error(std::string("No OpenGL ES 2.0 context: ") + SDL_GetError());
    std::fprintf(stderr, "matnes: %s\n", matnes::ScreenRenderer::contextDescription().c_str());
    SDL_GL_SetSwapInterval(1); // Present once per display refresh; the pacer follows it.
    {
        // What the picture goes out on (diagnosing slow presentation on a TV).
        SDL_DisplayMode current{};
        const int index = SDL_GetWindowDisplayIndex(window.get());
        if (index >= 0 && SDL_GetCurrentDisplayMode(index, &current) == 0) {
            std::fprintf(stderr, "matnes: display %dx%d@%d Hz (%s), swap interval %d\n", current.w, current.h,
                         current.refresh_rate, SDL_GetCurrentVideoDriver(), SDL_GL_GetSwapInterval());
        }
    }

    matnes::ScreenTestPattern pattern;
    auto renderer = std::make_unique<matnes::ScreenRenderer>(session.frames() ? *session.frames() : pattern.frames());
    matnes::input::Bindings bindings = loadBindings();
    std::vector<Controller> controllers; // In connection order: [0] player 1, [1] player 2.
    matnes::menu::PauseMenu menu;
    matnes::ScreenFrames menuFrames;
    auto menuRenderer = std::make_unique<matnes::ScreenRenderer>(menuFrames);
    bool fullscreen = kmsdrmVideo;
    DisplaySettings display = loadDisplaySettings();
    if (options.runAhead) {
        display.runAhead = *options.runAhead;
        saveDisplaySettings(display);
    }
    if (options.displayMode || options.blend || options.pixels) {
        if (options.displayMode) display.displayMode = *options.displayMode;
        if (options.blend) display.blend = *options.blend;
        if (options.pixels) display.pixels = *options.pixels;
        saveDisplaySettings(display);
    }
    const auto blendMode = [](const std::string &value) {
        return value == "on" ? matnes::BlendMode::On : value == "off" ? matnes::BlendMode::Off : matnes::BlendMode::Auto;
    };
    session.setBlend(blendMode(display.blend));
    bool integerScale = display.integerScale;
    session.setRunAhead(display.runAhead);
    renderer->setIntegerScale(integerScale);
    renderer->setPixelMode(display.pixels);
    menuRenderer->setIntegerScale(integerScale);
    std::string menuMessage;
    bool menuChord = false;
    // H: warn when the game does not run at full speed: the emulation is too
    // slow, or the display/presentation is (see the 1 s check below).
    std::string slowWarning;
    std::string bannerText; // The warning the game renderer shows as its banner.
    int slowSeconds = 0;
    double lastSlowReport = -100;
    double windowEmulateMs = 0;
    uint64_t windowPictures = 0;
    // Audio output: AUDIODEV (or --audio-device) wins over the menu's saved
    // choice; MATNES_AUTO_AUDIODEV (the Pi's start.sh: the HDMI port the TV is
    // on) is what "default" means when nothing explicit is set.
    const std::string explicitAudio = std::getenv("AUDIODEV") ? std::getenv("AUDIODEV") : "";
    const std::string autoAudio =
        explicitAudio.empty() && std::getenv("MATNES_AUTO_AUDIODEV") ? std::getenv("MATNES_AUTO_AUDIODEV") : "";
    const std::string defaultAlsa = explicitAudio.empty() ? autoAudio : explicitAudio;
    AudioOut audioOut;
    std::string audioLabel;
    std::string audioSaved; // The choice now open (display.txt form).
    const auto audioChoices = [&] {
        std::vector<std::string> names;
        for (int i = 0, n = SDL_GetNumAudioDevices(0); i < n; ++i) {
            if (const char *name = SDL_GetAudioDeviceName(i, 0)) names.emplace_back(name);
        }
        const char *driver = SDL_GetCurrentAudioDriver();
        auto list = matnes::audiodev::choices(names, driver && std::string_view(driver) == "alsa", defaultAlsa);
        if (!explicitAudio.empty()) list[0].label = "SET: " + matnes::audiodev::label(explicitAudio);
        return list;
    };
    const auto openAudio = [&](const matnes::audiodev::Choice &choice) {
        // SDL's default device follows AUDIODEV (ALSA); a named device does not.
        if (choice.sdlName.empty()) setEnvironment("AUDIODEV", choice.alsaName);
        const bool ok = audioOut.reopen(choice.sdlName.empty() ? nullptr : choice.sdlName.c_str());
        audioLabel = ok ? choice.label : "NONE";
        audioSaved = choice.saved;
        return ok;
    };
    {
        const auto list = audioChoices();
        int index = 0;
        if (explicitAudio.empty() && !display.audioOutput.empty()) {
            index = matnes::audiodev::find(list, display.audioOutput);
            if (index < 0) {
                menuMessage = matnes::audiodev::label(display.audioOutput) + " IS GONE: DEFAULT SOUND";
                std::fprintf(stderr, "matnes: saved audio output \"%s\" is not connected; using the default\n",
                             display.audioOutput.c_str());
                index = 0;
            }
        }
        if (!openAudio(list[static_cast<std::size_t>(index)]) && index != 0) {
            menuMessage = "SOUND FAILED ON " + list[static_cast<std::size_t>(index)].label + ": DEFAULT";
            openAudio(list[0]);
        }
    }
    audioOut.setLowLatency(display.lowLatencyAudio);
    session.setAudioRate(AudioOut::rate);
    double inputPolled = 0;    // When this refresh's input was read (LAT).
    double latencyMs = 0;      // Smoothed input poll -> finished swap.
    std::unique_ptr<DebugWindow> debugWindow;
    if (options.debugSnapshot) session.setDebugging(true);
    std::string searchNote;
    double lastDebug = 0;
    bool debugDirty = false;
    struct {
        matnes::StageTiming emulate, draw, swap, finish;
    } timing;
    // LAT: glFinish after the swap keeps at most one picture queued. On a slow
    // GL stack it can cost more than a refresh, so it is turned off when it
    // does (MATNES_GL_FINISH=1 keeps it, =0 never uses it).
    const char *finishEnv = std::getenv("MATNES_GL_FINISH");
    const bool finishForced = finishEnv && (std::string(finishEnv) == "0" || std::string(finishEnv) == "1");
    bool glFinishOn = !finishEnv || std::string(finishEnv) != "0";
    double windowSwapMs = 0, windowFinishMs = 0;
    int windowRefreshes = 0;
    // Test aid: MATNES_SIMULATE_HZ=30 paces the loop like a display at that
    // rate (offscreen SDL has no vsync), to check slow-display handling.
    const char *simulateEnv = std::getenv("MATNES_SIMULATE_HZ");
    const double simulateHz = simulateEnv ? std::atof(simulateEnv) : 0.0;
    double nextSimulatedRefresh = 0;
    matnes::PresentationLog log;
    double lastSwap = 0, lastInfo = seconds(), displayInterval = 1.0 / 60;
    uint64_t infoPictures = 0;
    std::string info;
    const auto reportTiming = [&] {
        const auto line = [](const char *name, const matnes::StageTiming &t) {
            std::fprintf(stderr, "matnes: %-8s mean %.2f ms  p95 %.1f ms  max %.1f ms\n", name, t.mean(),
                         t.percentile(0.95), t.max());
        };
        line("emulate", timing.emulate);
        line("draw", timing.draw);
        line("swap", timing.swap);
        if (timing.finish.count()) line("glFinish", timing.finish);
        const auto &p = log.stats();
        std::fprintf(stderr, "matnes: presentations %llu new %llu repeated %llu skipped %llu display ~%.2f Hz\n",
                     static_cast<unsigned long long>(p.presentations), static_cast<unsigned long long>(p.newPictures),
                     static_cast<unsigned long long>(p.repeats), static_cast<unsigned long long>(p.skipped),
                     1.0 / displayInterval);
        if (renderer->pixelMode() != matnes::PixelMode::Sharp && renderer->gpuScaling()) {
            std::fprintf(stderr, "matnes: pixels %s, 2x scaling on the GPU once per picture\n",
                         matnes::pixelModeName(renderer->pixelMode()));
        } else if (renderer->pixelMode() != matnes::PixelMode::Sharp) {
            std::fprintf(stderr, "matnes: pixels %s, 2x scaling on the CPU (no GPU support), last %.2f ms per picture\n",
                         matnes::pixelModeName(renderer->pixelMode()), renderer->lastScaleMilliseconds());
        }
    };
    int slot = 1;
    int recordings = 0;
    bool rewinding = false;
    double lastRewind = 0;
    const auto slotPath = [&](int n) { return romPath + ".slot" + std::to_string(n) + ".mnss"; };
    const auto setTitle = [&](const std::string &note) {
        std::string text = title + "  [slot " + std::to_string(slot) + "]";
        if (!slowWarning.empty()) text += "  !! " + slowWarning;
        if (!info.empty()) text += "  " + info;
        if (session.recording()) text += "  REC";
        if (session.playing()) text += "  PLAY";
        if (spriteDump) text += "  SPRITE DUMP";
        if (levelMap) text += "  LEVEL MAP";
        if (!note.empty()) text += "  " + note;
        SDL_SetWindowTitle(window.get(), text.c_str());
    };
    const auto saveSlot = [&] {
        if (!session.saveSlot(slot)) return setTitle("save failed: " + session.error());
        std::ofstream out(slotPath(slot), std::ios::binary | std::ios::trunc);
        out << *session.slotState(slot);
        menuMessage = "SAVED IN SLOT " + std::to_string(slot);
        setTitle(out ? "saved" : "saved (file not written)");
    };
    const auto loadSlot = [&] {
        bool ok = session.hasSlot(slot) ? session.loadSlot(slot) : false;
        if (!session.hasSlot(slot)) {
            std::ifstream in(slotPath(slot), std::ios::binary);
            if (in) ok = session.importSlot(slot, std::string{std::istreambuf_iterator<char>(in), {}});
        }
        audioOut.clear();
        menuMessage = ok ? "LOADED SLOT " + std::to_string(slot) : "SLOT " + std::to_string(slot) + " IS EMPTY";
        setTitle(ok ? "loaded" : "nothing to load in this slot");
    };
    const auto toggleRecording = [&] {
        if (!session.recording()) {
            setTitle(session.startRecording() ? "" : "recording failed: " + session.error());
            return;
        }
        const auto text = session.stopRecording();
        const std::string path = romPath + "." + std::to_string(++recordings) + ".mnr";
        std::ofstream out(path);
        out << *text;
        std::fprintf(stderr, "matnes: wrote %s\n", path.c_str());
        setTitle(out ? "recording saved" : "recording NOT saved");
    };
    const auto toggleSpriteDump = [&] {
        if (spriteDump) return setTitle(stopSpriteDump());
        spriteDump = std::make_unique<matnes::SpriteDumper>(std::filesystem::path(romPath + ".sprites"));
        attachDumps();
        report("sprite dump on: " + spriteDump->folder().string());
        setTitle("");
    };
    const auto toggleLevelMap = [&] {
        if (levelMap) return setTitle(stopLevelMap());
        levelMap = std::make_unique<matnes::LevelMapper>(std::filesystem::path(romPath + ".map"));
        attachDumps();
        report("level map on: " + romPath + ".map-NNN.png");
        setTitle("");
    };
    const auto filterRam = [&](matnes::debugview::RamSearch::Filter filter, const char *name) {
        if (!session.machine()) return;
        session.ramSearch().filter(matnes::debugview::readRam(*session.machine()), filter);
        searchNote = std::string("(LAST: ") + name + ")";
        debugDirty = true;
    };

    const auto cycleMode = [&] {
        if (!session.loaded() || romBytes.empty()) return;
        // NTSC machine 60 Hz -> PAL locked -> exact PAL 50 Hz; restarts, remembered per game.
        report(battery.flush()); // The restart below starts a new machine.
        if (gameProfile) {
            // A chosen board: M switches its machine between NTSC and PAL (remembered).
            gameProfile->region = gameProfile->region == matnes::Region::Pal ? matnes::Region::Ntsc : matnes::Region::Pal;
            saveBoard(crc, *gameProfile);
            std::istringstream input(std::string(romBytes.begin(), romBytes.end()), std::ios::binary);
            if (!session.load(matnes::cartrige::loadRom(input), *gameProfile)) throw std::runtime_error(session.error());
        } else {
            mode = mode == matnes::RegionMode::Hz60        ? matnes::RegionMode::PalLocked
                   : mode == matnes::RegionMode::PalLocked ? matnes::RegionMode::Pal50
                                                           : matnes::RegionMode::Hz60;
            if (!session.load(romBytes, mode)) throw std::runtime_error(session.error());
        }
        report(battery.attach(romPath, seconds()));
        session.setAudioRate(AudioOut::rate);
        session.setDebugging(debugWindow != nullptr);
        renderer = std::make_unique<matnes::ScreenRenderer>(*session.frames());
        renderer->setIntegerScale(integerScale);
        renderer->setPixelMode(display.pixels);
        bannerText.clear();
        audioOut.clear();
        log.reset();
        infoPictures = 0;
        info.clear();
        if (gameProfile) {
            const std::string machine = matnes::regionName(gameProfile->region.value_or(matnes::Region::Ntsc));
            std::string upperMachine = machine;
            for (char &c : upperMachine) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            menuMessage = "MACHINE " + upperMachine + ": RESTARTED";
            setTitle(machine + " machine (restarted, saved for this board)");
        } else {
            saveChoice(crc, mode);
            menuMessage = std::string("MODE ") + modeName(mode) + ": RESTARTED";
            setTitle(std::string("mode ") + modeName(mode) + " (restarted, saved)");
        }
    };
    // Fullscreen display modes: SDL's list for the window's display, the
    // desktop mode, and what the saved choice means right now.
    const auto availableModes = [&] {
        std::vector<matnes::display::Mode> modes;
        const int index = std::max(0, SDL_GetWindowDisplayIndex(window.get()));
        for (int i = 0; i < SDL_GetNumDisplayModes(index); ++i) {
            SDL_DisplayMode mode{};
            if (SDL_GetDisplayMode(index, i, &mode) == 0) modes.push_back({mode.w, mode.h, mode.refresh_rate});
        }
        return modes;
    };
    const auto desktopMode = [&] {
        SDL_DisplayMode mode{};
        SDL_GetDesktopDisplayMode(std::max(0, SDL_GetWindowDisplayIndex(window.get())), &mode);
        return matnes::display::Mode{mode.w, mode.h, mode.refresh_rate};
    };
    // nullopt = keep the desktop mode (borderless fullscreen, no mode switch).
    const auto chosenMode = [&]() -> std::optional<matnes::display::Mode> {
        if (display.displayMode == "desktop") return std::nullopt;
        if (display.displayMode == "auto") {
            // Under a desktop (X11, Wayland) a real mode switch is fragile: on
            // laptops it showed black or striped pictures until Alt+Tab. Only
            // switch there when the desktop runs too slow (e.g. 4K at 30 Hz).
            const char *driver = SDL_GetCurrentVideoDriver();
            const bool desktopSession = driver && std::string_view(driver) != "KMSDRM";
            if (desktopSession && desktopMode().refresh >= 50) return std::nullopt;
            return matnes::display::autoMode(availableModes(), desktopMode());
        }
        return matnes::display::parse(display.displayMode);
    };
    const auto displayModeLabel = [&] {
        const auto mode = chosenMode();
        const std::string shown = matnes::display::name(mode ? *mode : desktopMode());
        return display.displayMode == shown ? shown : display.displayMode + " (" + shown + ")";
    };
    const auto applyFullscreen = [&] {
        const auto mode = fullscreen ? chosenMode() : std::nullopt;
        if (fullscreen && mode) {
            SDL_DisplayMode wanted{0, mode->width, mode->height, mode->refresh, nullptr}, closest{};
            const int index = std::max(0, SDL_GetWindowDisplayIndex(window.get()));
            if (SDL_GetClosestDisplayMode(index, &wanted, &closest) && SDL_SetWindowDisplayMode(window.get(), &closest) == 0 &&
                SDL_SetWindowFullscreen(window.get(), SDL_WINDOW_FULLSCREEN) == 0) {
                std::fprintf(stderr, "matnes: fullscreen %dx%d@%d Hz (%s)\n", closest.w, closest.h, closest.refresh_rate,
                             display.displayMode.c_str());
            } else {
                std::fprintf(stderr, "matnes: display mode %s not available (%s); using the desktop mode\n",
                             matnes::display::name(*mode).c_str(), SDL_GetError());
                SDL_SetWindowFullscreen(window.get(), SDL_WINDOW_FULLSCREEN_DESKTOP);
            }
        } else {
            SDL_SetWindowFullscreen(window.get(), fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        }
        const char *driver = SDL_GetCurrentVideoDriver();
        const bool kmsdrm = driver && std::string_view(driver) == "KMSDRM";
        SDL_ShowCursor(fullscreen || kmsdrm ? SDL_DISABLE : SDL_ENABLE);
    };
    const auto toggleFullscreen = [&] {
        fullscreen = !fullscreen || kmsdrmVideo; // KMS/DRM has no windows to go back to.
        applyFullscreen();
    };
    const auto blendLabel = [&] {
        if (display.blend != "auto") return display.blend;
        return std::string(session.loaded() && session.blendPictures() ? "auto (on)" : "auto (off)");
    };
    const auto toggleSpriteLimit = [&] {
        session.setSpriteLimit(!session.spriteLimit());
        saveSpriteLimit(crc, session.spriteLimit());
        menuMessage = session.spriteLimit() ? "SPRITES: 8 PER LINE" : "SPRITES: ALL";
        setTitle(session.spriteLimit() ? "sprite limit on (hardware)" : "sprite limit off (all sprites)");
    };
    const auto toggleScale = [&] {
        integerScale = !integerScale;
        renderer->setIntegerScale(integerScale);
        menuRenderer->setIntegerScale(integerScale);
        display.integerScale = integerScale;
        saveDisplaySettings(display);
    };
    const auto openMenu = [&] {
        menu.show();
        menuMessage.clear();
        if (session.loaded() && !session.paused()) session.setPaused(true);
        audioOut.clear();
    };
    const auto closeMenu = [&] {
        menu.hide();
        if (session.loaded()) session.setPaused(false);
    };
    const auto modeLabel = [&] {
        switch (mode) {
        case matnes::RegionMode::Hz60: return std::string("60 Hz NTSC");
        case matnes::RegionMode::PalLocked: return std::string("PAL locked");
        case matnes::RegionMode::Pal50: return std::string("PAL 50 Hz");
        default: return std::string(modeName(mode));
        }
    };
    const auto keyName = [](int32_t key) { return std::string(SDL_GetKeyName(static_cast<SDL_Keycode>(key))); };
    const auto menuStatus = [&] {
        matnes::menu::Status status;
        status.version = matnes::version;
        status.mode = modeLabel();
        status.slot = slot;
        status.slotUsed = session.hasSlot(slot) || (!romPath.empty() && std::filesystem::exists(slotPath(slot)));
        status.fullscreen = fullscreen;
        status.integerScale = integerScale;
        status.displayMode = displayModeLabel();
        status.blend = blendLabel();
        status.pixels = matnes::pixelModeName(display.pixels);
        status.spriteLimit = session.spriteLimit();
        status.runAhead = session.runAhead();
        status.lowLatencyAudio = display.lowLatencyAudio;
        status.audioOutput = audioLabel;
        status.latencyMs = latencyMs;
        status.console = options.console;
        status.message = menuMessage;
        status.buildType = matnes::buildType;
        status.warning = slowWarning;
        return status;
    };
    std::function<void()> backToLauncher; // Set up with the console ROM list below.
    const auto runCommand = [&](const matnes::menu::Command &command) -> bool { // false = quit
        using K = matnes::menu::CommandKind;
        switch (command.kind) {
        case K::Resume: closeMenu(); break;
        case K::Quit:
            if (options.console && backToLauncher) {
                backToLauncher();
                break;
            }
            return false;
        case K::CycleMode: cycleMode(); session.setPaused(true); break;
        case K::ToggleFullscreen: toggleFullscreen(); break;
        case K::ToggleScale: toggleScale(); break;
        case K::CycleDisplayMode: {
            const auto list = matnes::display::choices(availableModes());
            const auto at = std::find(list.begin(), list.end(), display.displayMode);
            const auto index = at == list.end() ? 0 : static_cast<long>(at - list.begin());
            const auto size = static_cast<long>(list.size());
            display.displayMode = list[static_cast<std::size_t>(((index + command.step) % size + size) % size)];
            saveDisplaySettings(display);
            if (fullscreen) applyFullscreen();
            std::string text = "DISPLAY " + displayModeLabel();
            for (char &c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            menuMessage = text;
            break;
        }
        case K::CycleBlend: {
            static const char *order[] = {"auto", "on", "off"};
            int index = display.blend == "on" ? 1 : display.blend == "off" ? 2 : 0;
            index = ((index + command.step) % 3 + 3) % 3;
            display.blend = order[index];
            session.setBlend(blendMode(display.blend));
            saveDisplaySettings(display);
            break;
        }
        case K::CyclePixels: {
            const matnes::PixelMode order[] = {matnes::PixelMode::Sharp, matnes::PixelMode::Rounded, matnes::PixelMode::Smooth};
            int index = display.pixels == matnes::PixelMode::Rounded ? 1 : display.pixels == matnes::PixelMode::Smooth ? 2 : 0;
            index = ((index + command.step) % 3 + 3) % 3;
            display.pixels = order[index];
            renderer->setPixelMode(display.pixels);
            saveDisplaySettings(display);
            break;
        }
        case K::ToggleSpriteLimit: toggleSpriteLimit(); break;
        case K::CycleRunAhead:
            display.runAhead = (display.runAhead + 1) % 3;
            session.setRunAhead(display.runAhead);
            saveDisplaySettings(display);
            menuMessage = display.runAhead == 0 ? "RUN-AHEAD OFF" : "RUN-AHEAD " + std::to_string(display.runAhead);
            break;
        case K::ToggleAudioLatency:
            display.lowLatencyAudio = !display.lowLatencyAudio;
            audioOut.setLowLatency(display.lowLatencyAudio);
            audioOut.clear();
            saveDisplaySettings(display);
            break;
        case K::CycleAudioOutput: {
            const auto list = audioChoices();
            int index = matnes::audiodev::find(list, audioSaved);
            const int count = static_cast<int>(list.size());
            index = ((std::max(index, 0) + command.step) % count + count) % count;
            const auto &choice = list[static_cast<std::size_t>(index)];
            if (openAudio(choice)) {
                menuMessage = "SOUND: " + choice.label;
            } else {
                menuMessage = "NO SOUND ON " + choice.label;
            }
            audioOut.clear();
            if (explicitAudio.empty()) {
                display.audioOutput = audioSaved;
                saveDisplaySettings(display);
            } else {
                menuMessage += " (NOT SAVED: AUDIODEV SET)";
            }
            break;
        }
        case K::SaveSlot: if (session.loaded() && !romPath.empty()) saveSlot(); break;
        case K::LoadSlot: if (session.loaded() && !romPath.empty()) { loadSlot(); session.setPaused(true); } break;
        case K::ResetGame: session.reset(); closeMenu(); break;
        case K::BindingsChanged: {
            const auto standard = matnes::input::defaults().players[command.player];
            auto &player = bindings.players[command.player];
            if (command.keyboard) {
                player.keys = standard.keys;
                player.altKeys = standard.altKeys;
            } else {
                player.pad = standard.pad;
                player.padCustom = false;
            }
            saveText("input.txt", matnes::input::format(bindings));
            menuMessage = "DEFAULTS RESTORED";
            break;
        }
        default: break;
        }
        return true;
    };
    const auto menuInput = [&](matnes::menu::MenuInput input) -> bool {
        return runCommand(menu.handle(input, slot));
    };
    // The menu is drawn over the dimmed newest game picture (or the test pattern).
    const auto composeMenu = [&] {
        matnes::debugview::Image picture(matnes::ScreenFrames::width, matnes::ScreenFrames::height);
        const auto &source = session.frames() ? session.frames()->completed() : pattern.frames().completed();
        for (std::size_t i = 0; i < source.size(); ++i) {
            for (std::size_t c = 0; c < 4; ++c) picture.rgba[i * 4 + c] = source[i][c];
        }
        menu.draw(picture, menuStatus(), bindings, keyName);
        return picture;
    };

    // PI4: console mode starts in a fullscreen ROM list driven by the controller.
    std::optional<matnes::launcher::Launcher> launcher;
    bool inLauncher = false;
    std::string launcherMessage;
    // Without a desktop (KMS/DRM) the picture always fills the screen and there
    // is no pointer to use: hide SDL's cursor, also when one game is started directly.
    if (const char *driver = SDL_GetCurrentVideoDriver(); driver && std::string_view(driver) == "KMSDRM") {
        SDL_ShowCursor(SDL_DISABLE);
    }
    if (options.console) {
        std::vector<std::filesystem::path> directories(options.romDirectories.begin(), options.romDirectories.end());
        if (directories.empty()) {
            // A release package keeps Rostbit and the TROMs in share/matnes/roms next to bin/.
            std::filesystem::path bundled;
            if (char *base = SDL_GetBasePath()) {
                bundled = std::filesystem::path(base) / ".." / "share" / "matnes" / "roms";
                SDL_free(base);
                std::error_code error;
                if (!std::filesystem::is_directory(bundled, error)) bundled.clear();
            }
            directories = matnes::launcher::defaultDirectories(bundled.lexically_normal());
        }
        launcher.emplace(directories, true);
        inLauncher = !session.loaded();
        if (!options.launcherSnapshot && !options.exitAfter && !fullscreen) toggleFullscreen();
    }
    // KMS/DRM: already fullscreen; apply the chosen display mode (auto keeps a
    // 50-60 Hz screen mode up to 1080p, see display::autoMode).
    if (kmsdrmVideo) applyFullscreen();
    const auto startGame = [&](const std::filesystem::path &path, std::optional<matnes::ExplicitProfile> profile) {
        try {
            loadGame(path.string(), false, profile);
        } catch (const BoardChoiceNeeded &) {
            launcher->askBoard(path); // FME-7/5B x NTSC/PAL rows; Select comes back here.
            return;
        } catch (const std::exception &e) {
            launcherMessage = std::string("CANNOT START: ") + e.what();
            return;
        }
        session.setDebugging(debugWindow != nullptr);
        renderer = std::make_unique<matnes::ScreenRenderer>(*session.frames());
        renderer->setIntegerScale(integerScale);
        renderer->setPixelMode(display.pixels);
        bannerText.clear();
        audioOut.clear();
        log.reset();
        infoPictures = 0;
        info.clear();
        inLauncher = false;
        title = std::string("matnes ") + matnes::version + " – " + path.filename().string();
        setTitle("");
    };
    backToLauncher = [&] {
        menu.hide();
        report(battery.flush());
        battery.detach();
        session.unload();
        romPath.clear();
        audioOut.clear();
        launcherMessage.clear();
        inLauncher = true;
    };
    const auto launcherInput = [&](matnes::menu::MenuInput input) -> bool { // false = quit
        const auto command = launcher->handle(input);
        using A = matnes::launcher::Action;
        switch (command.action) {
        case A::Start: startGame(command.rom, command.profile); break;
        case A::Rescan: launcherMessage = "FOUND " + std::to_string(launcher->roms().size()) + " GAMES"; break;
        case A::Shutdown: {
            // Safe shut down from the controller (Pi on a TV).
            const char *shutdownCommand = std::getenv("MATNES_SHUTDOWN_COMMAND");
            std::fprintf(stderr, "matnes: shutting down\n");
            reportAudio(session, audioOut);
            const int result = std::system(shutdownCommand ? shutdownCommand : "systemctl poweroff");
            if (result != 0) {
                launcherMessage = "SHUT DOWN FAILED (" + std::to_string(result) + ")";
                return true;
            }
            return false;
        }
        case A::Quit: return false;
        default: break;
        }
        return true;
    };
    const auto composeLauncher = [&] {
        matnes::debugview::Image picture(matnes::ScreenFrames::width, matnes::ScreenFrames::height);
        launcher->draw(picture, std::string(matnes::version) + " " + matnes::buildType, launcherMessage);
        return picture;
    };
    if (options.launcherSnapshot && launcher) {
        const auto image = composeLauncher();
        std::ofstream out(*options.launcherSnapshot, std::ios::binary);
        out << "P6\n" << image.width << ' ' << image.height << "\n255\n";
        for (std::size_t i = 0; i < image.rgba.size(); i += 4) out.write(reinterpret_cast<const char *>(&image.rgba[i]), 3);
        return 0;
    }

    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_QUIT:
                reportAudio(session, audioOut);
                reportTiming();
                return 0;
            case SDL_KEYDOWN: {
                const SDL_Keycode pressed = event.key.keysym.sym;
                if (menu.capturing()) {
                    if (event.key.repeat) break;
                    if (pressed == SDLK_ESCAPE) {
                        menu.cancelCapture();
                    } else if (menu.captureKeyboard()) {
                        if (menu.acceptKey(bindings, pressed)) {
                            saveText("input.txt", matnes::input::format(bindings));
                            menuMessage = "BUTTON SET";
                        } else {
                            menuMessage = "THAT KEY IS RESERVED";
                        }
                    }
                    break;
                }
                if ((pressed == SDLK_RETURN && (event.key.keysym.mod & KMOD_ALT)) ||
                    (pressed == SDLK_f && !event.key.repeat)) {
                    toggleFullscreen();
                    break;
                }
                if (inLauncher || menu.open()) {
                    using MI = matnes::menu::MenuInput;
                    std::optional<MI> input;
                    if (pressed == SDLK_UP || pressed == SDLK_w) input = MI::Up;
                    if (pressed == SDLK_DOWN || pressed == SDLK_s) input = MI::Down;
                    if (pressed == SDLK_LEFT || pressed == SDLK_a) input = MI::Left;
                    if (pressed == SDLK_RIGHT || pressed == SDLK_d) input = MI::Right;
                    if (pressed == SDLK_RETURN || pressed == SDLK_SPACE || pressed == SDLK_k) input = MI::Select;
                    if (pressed == SDLK_ESCAPE || pressed == SDLK_BACKSPACE || pressed == SDLK_j) input = MI::Back;
                    if (input && !(inLauncher ? launcherInput(*input) : menuInput(*input))) {
                        reportAudio(session, audioOut);
                        reportTiming();
                        return 0;
                    }
                    break;
                }
                if (pressed == SDLK_ESCAPE) {
                    openMenu();
                    break;
                }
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
                if (session.loaded() && !romPath.empty()) {
                    const SDL_Keycode key = event.key.keysym.sym;
                    if (key >= SDLK_0 && key <= SDLK_9) {
                        slot = key - SDLK_0;
                        setTitle("");
                    }
                    if (key == SDLK_F5) saveSlot();
                    if (key == SDLK_F9) loadSlot();
                    if (key == SDLK_F12 && (event.key.keysym.mod & KMOD_SHIFT)) {
                        toggleSpriteDump();
                    } else if (key == SDLK_F12 && (event.key.keysym.mod & KMOD_CTRL)) {
                        toggleLevelMap();
                    } else if (key == SDLK_F12) {
                        toggleRecording();
                    }
                    if (key == SDLK_TAB) rewinding = true;
                    if (key == SDLK_m) cycleMode();
                    if (key == SDLK_l) toggleSpriteLimit();
                }
                break;
            }
            case SDL_KEYUP:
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
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) rewinding = false; // Keys: polled with focus.
                break;
            // Hotplug: every joystick is opened; known ones as game controllers.
            case SDL_JOYDEVICEADDED: {
                Controller controller;
                if (SDL_IsGameController(event.jdevice.which)) {
                    controller.game = SDL_GameControllerOpen(event.jdevice.which);
                    controller.joystick = controller.game ? SDL_GameControllerGetJoystick(controller.game) : nullptr;
                } else {
                    controller.joystick = SDL_JoystickOpen(event.jdevice.which);
                }
                if (!controller.joystick) break;
                controller.id = SDL_JoystickInstanceID(controller.joystick);
                const bool known = std::any_of(controllers.begin(), controllers.end(),
                                               [&](const Controller &c) { return c.id == controller.id; });
                if (known) break;
                controllers.push_back(controller);
                std::fprintf(stderr, "matnes: controller %zu: %s (%s)\n", controllers.size(),
                             SDL_JoystickName(controller.joystick), controller.game ? "standard layout" : "raw joystick");
                break;
            }
            case SDL_JOYDEVICEREMOVED:
                for (auto it = controllers.begin(); it != controllers.end(); ++it) {
                    if (it->id != event.jdevice.which) continue;
                    if (it->game) SDL_GameControllerClose(it->game); else SDL_JoystickClose(it->joystick);
                    controllers.erase(it);
                    break;
                }
                break;
            // Controller input for the menu and for capturing a binding.
            case SDL_JOYBUTTONDOWN:
            case SDL_JOYHATMOTION:
            case SDL_JOYAXISMOTION: {
                using PI = matnes::input::PadInput;
                std::optional<PI> pad;
                if (event.type == SDL_JOYBUTTONDOWN) pad = PI{PI::Kind::Button, event.jbutton.button, 0};
                if (event.type == SDL_JOYHATMOTION && event.jhat.value != SDL_HAT_CENTERED &&
                    (event.jhat.value & (event.jhat.value - 1)) == 0) {
                    pad = PI{PI::Kind::Hat, event.jhat.hat, event.jhat.value};
                }
                if (event.type == SDL_JOYAXISMOTION && std::abs(event.jaxis.value) > 24000) {
                    pad = PI{event.jaxis.value > 0 ? PI::Kind::AxisPlus : PI::Kind::AxisMinus, event.jaxis.axis, 0};
                }
                if (!pad) break;
                if (menu.capturing()) {
                    if (!menu.captureKeyboard()) {
                        menu.acceptPad(bindings, *pad);
                        saveText("input.txt", matnes::input::format(bindings));
                        menuMessage = "BUTTON SET";
                    }
                    break;
                }
                if (!menu.open() && !inLauncher) break; // In the game the controller is polled below.
                using MI = matnes::menu::MenuInput;
                std::optional<MI> input;
                if (pad->kind == PI::Kind::Hat) {
                    input = pad->value == SDL_HAT_UP ? MI::Up : pad->value == SDL_HAT_DOWN ? MI::Down
                          : pad->value == SDL_HAT_LEFT ? MI::Left : MI::Right;
                } else if (pad->kind == PI::Kind::AxisMinus || pad->kind == PI::Kind::AxisPlus) {
                    const bool vertical = pad->index % 2 == 1;
                    input = vertical ? (pad->kind == PI::Kind::AxisMinus ? MI::Up : MI::Down)
                                     : (pad->kind == PI::Kind::AxisMinus ? MI::Left : MI::Right);
                } else {
                    input = pad->index == 0 ? MI::Select : MI::Back; // Bottom face = select, others back.
                }
                if (!(inLauncher ? launcherInput(*input) : menuInput(*input))) {
                    reportAudio(session, audioOut);
                    reportTiming();
                    return 0;
                }
                break;
            }
            case SDL_CONTROLLERBUTTONDOWN:
                // Guide on a known controller toggles the menu (Select+Start works on all).
                if (event.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE && !menu.capturing()) {
                    if (menu.open()) closeMenu(); else openMenu();
                }
                break;
            default: break;
            }
        }
        // Select+Start on any controller opens the menu (on the press, not while held).
        bool chord = false;
        for (std::size_t i = 0; i < controllers.size() && i < 2; ++i) {
            const uint8_t mask = controllerButtons(controllers[i], bindings.players[i]);
            chord = chord || ((mask & matnes::button::select) && (mask & matnes::button::start));
        }
        if (chord && !menuChord && !menu.open() && !menu.capturing() && !inLauncher) openMenu();
        menuChord = chord;
        if (session.loaded() && !menu.open()) {
            // LAT: input is read here, as late as possible before emulating.
            inputPolled = seconds();
            const bool focused = SDL_GetKeyboardFocus() == window.get();
            for (unsigned player = 0; player < 2; ++player) {
                uint8_t mask = focused ? keyboardButtons(bindings.players[player]) : 0;
                if (player < controllers.size()) mask |= controllerButtons(controllers[player], bindings.players[player]);
                session.setButtons(player, mask);
            }
            const double emulateStart = seconds();
            if (rewinding) {
                // Hold Tab: step back one saved state about six times a second.
                if (seconds() - lastRewind > 0.16) {
                    lastRewind = seconds();
                    setTitle(session.rewindStep() ? "rewind" : "no older state");
                    audioOut.clear();
                }
            } else {
                // Emulate first, then present the newest whole picture. With
                // --exit-after the count is exact: never run past it.
                const int limit = options.exitAfter == 0
                                      ? matnes::FramePacer::maxPerCallback
                                      : static_cast<int>(std::min<uint64_t>(
                                            matnes::FramePacer::maxPerCallback,
                                            options.exitAfter - std::min(options.exitAfter, session.pictureNumber())));
                session.advance(seconds(), limit);
            }
            timing.emulate.add((seconds() - emulateStart) * 1000);
            windowEmulateMs += (seconds() - emulateStart) * 1000;
            if (!session.loaded()) throw std::runtime_error("emulation stopped: " + session.error());
            audioOut.feed(session);
            if (options.exitAfter != 0 && session.pictureNumber() >= options.exitAfter) {
                const auto byte = [&](uint16_t address) { return session.machine()->peek(address).value_or(0); };
                std::printf("pictures=%llu $0010=%02X %02X %02X %02X $6000=%02X\n",
                            static_cast<unsigned long long>(session.pictureNumber()), byte(0x10), byte(0x11),
                            byte(0x12), byte(0x13), byte(0x6000));
                reportAudio(session, audioOut);
                reportTiming();
                if (options.menuSnapshot) {
                    menu.show();
                    const auto image = composeMenu();
                    std::ofstream out(*options.menuSnapshot, std::ios::binary);
                    out << "P6\n" << image.width << ' ' << image.height << "\n255\n";
                    for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
                        out.write(reinterpret_cast<const char *>(&image.rgba[i]), 3);
                    }
                }
                if (options.screenSnapshot) {
                    // The latest picture as the GL renderer draws it (ES 2.0 or 3.0).
                    int drawableWidth = 0, drawableHeight = 0;
                    SDL_GL_GetDrawableSize(window.get(), &drawableWidth, &drawableHeight);
                    renderer->draw(drawableWidth, drawableHeight);
                    const auto rgba = matnes::ScreenRenderer::readPixels(drawableWidth, drawableHeight);
                    if (renderer->pixelMode() != matnes::PixelMode::Sharp) {
                        // The renderer's 2x picture against the CPU reference (pixel_scaler.h).
                        const auto &picture = session.frames()->completed();
                        std::vector<uint32_t> source(picture.size()), reference(4 * picture.size());
                        std::memcpy(source.data(), picture.data(), source.size() * sizeof(uint32_t));
                        matnes::scale2x(renderer->pixelMode(), source, matnes::ScreenFrames::width,
                                        matnes::ScreenFrames::height, reference);
                        const auto scaled = renderer->readScaled();
                        std::size_t differ = scaled.size() == reference.size() ? 0 : reference.size();
                        for (std::size_t i = 0; i < scaled.size() && i < reference.size(); ++i) {
                            if ((scaled[i] ^ reference[i]) & 0x00ffffffu) ++differ; // RGB (little-endian).
                        }
                        std::fprintf(stderr, "matnes: pixels %s, %zu of %zu scaled pixels differ from the CPU reference\n",
                                     matnes::pixelModeName(renderer->pixelMode()), differ, reference.size());
                    }
                    std::ofstream out(*options.screenSnapshot, std::ios::binary);
                    out << "P6\n" << drawableWidth << ' ' << drawableHeight << "\n255\n";
                    for (std::size_t i = 0; i < rgba.size(); i += 4) out.write(reinterpret_cast<const char *>(&rgba[i]), 3);
                }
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
        const double drawStart = seconds();
        if (inLauncher || menu.open()) {
            const matnes::debugview::Image picture = inLauncher ? composeLauncher() : composeMenu();
            for (std::size_t y = 0; y < matnes::ScreenFrames::height; ++y) {
                auto line = menuFrames.scanline(y);
                for (std::size_t x = 0; x < matnes::ScreenFrames::width; ++x) {
                    const std::size_t o = (y * matnes::ScreenFrames::width + x) * 4;
                    line[x] = {picture.rgba[o], picture.rgba[o + 1], picture.rgba[o + 2], 255};
                }
            }
            menuFrames.publish();
            menuRenderer->draw(width, height);
        } else {
            // The slowness warning: a small strip over the game picture, drawn
            // only when its text changes, so showing it costs nothing per refresh.
            if (slowWarning != bannerText) {
                matnes::debugview::Image banner(matnes::ScreenFrames::width, 20);
                if (!slowWarning.empty()) {
                    banner.fill(0, 0, banner.width, banner.height, {80, 0, 0, 255});
                    std::string upperText;
                    for (char c : slowWarning) upperText += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                    matnes::debugview::drawText(banner, 3, 2, upperText.substr(0, 42), {255, 220, 220, 255});
                    if (upperText.size() > 42) {
                        matnes::debugview::drawText(banner, 3, 11, upperText.substr(42, 42), {255, 220, 220, 255});
                    }
                    renderer->setBanner(banner.rgba, banner.width, banner.height);
                } else {
                    renderer->setBanner({}, 0, 0);
                }
                bannerText = slowWarning;
            }
            // Slow display (2+ pictures per refresh): mix the last two, so flicker stays visible.
            renderer->setBlend(session.loaded() && session.blendPictures());
            renderer->draw(width, height); // Uploads (and scales) only a new picture.
        }
        const double swapStart = seconds();
        timing.draw.add((swapStart - drawStart) * 1000);
        SDL_GL_SwapWindow(window.get()); // Present; blocks until the next refresh with vsync.
        if (simulateHz > 0) {
            nextSimulatedRefresh = std::max(nextSimulatedRefresh + 1.0 / simulateHz, seconds());
            while (seconds() < nextSimulatedRefresh) SDL_Delay(1);
        }
        const double finishStart = seconds();
        if (glFinishOn) matnes::ScreenRenderer::finish(); // LAT: at most one picture queued in the driver.
        const double swapEnd = seconds();
        windowSwapMs += (finishStart - swapStart) * 1000;
        windowFinishMs += (swapEnd - finishStart) * 1000;
        ++windowRefreshes;
        if (glFinishOn) timing.finish.add((swapEnd - finishStart) * 1000);
        if (inputPolled > 0 && !menu.open()) {
            const double ms = (swapEnd - inputPolled) * 1000;
            latencyMs = latencyMs == 0 ? ms : latencyMs + 0.05 * (ms - latencyMs);
        }
        timing.swap.add((finishStart - swapStart) * 1000);
        if (lastSwap > 0) {
            const double interval = swapEnd - lastSwap;
            if (interval > 0.002 && interval < 0.1) displayInterval += 0.05 * (interval - displayInterval);
        }
        lastSwap = swapEnd;
        if (session.loaded()) log.present(session.pictureNumber());
        report(battery.tick(swapEnd)); // Only writes when the game changed its RAM.
        if (swapEnd - lastInfo >= 1.0 && session.loaded()) {
            // Speed factor: new pictures per second against the machine's own rate.
            // Emulated pictures: shown ones plus those in between (several per
            // refresh on a slow display, blended or not shown).
            const uint64_t emulatedTotal = log.stats().newPictures + log.stats().skipped;
            const double rate = static_cast<double>(emulatedTotal - infoPictures) / (swapEnd - lastInfo);
            const uint64_t pictures = emulatedTotal - infoPictures;
            const bool running = !session.paused() && !menu.open() && !rewinding && pictures > 0;
            const double msPerPicture = pictures > 0 ? windowEmulateMs / static_cast<double>(pictures) : 0;
            // Target: the machine's own rate, or for PAL locked the display's
            // nominal refresh (the measured interval would follow the slowness).
            SDL_DisplayMode current{};
            const int displayIndex = SDL_GetWindowDisplayIndex(window.get());
            const double nominalHz = displayIndex >= 0 && SDL_GetCurrentDisplayMode(displayIndex, &current) == 0 &&
                                             current.refresh_rate > 0
                                         ? current.refresh_rate
                                         : 60.0;
            double target = matnes::picturesPerSecond(session.machine()->timing());
            if (session.mode() == matnes::RegionMode::PalLocked) {
                target = nominalHz * matnes::FramePacer::lockedPicturesPerRefresh(nominalHz);
            }
            const double measuredHz = 1.0 / displayInterval;
            const double presentMs = windowRefreshes ? (windowSwapMs + windowFinishMs) / windowRefreshes : 0;
            const double budgetMs = 1000.0 / target;
            // Two different problems: the emulation itself is too slow (over its
            // budget per picture), or the pictures do not reach the display in
            // time (a 30 Hz mode, or slow presentation by the GL stack).
            const bool emulationSlow = msPerPicture > 0.9 * budgetMs;
            const bool slowNow = rate / target < 0.98 || emulationSlow;
            slowSeconds = running && slowNow ? slowSeconds + 1 : (running ? 0 : slowSeconds);
            if (slowSeconds >= 2) {
                char text[120];
                if (emulationSlow) {
                    std::snprintf(text, sizeof text, "Emulation too slow: %.1f ms per picture, budget %.1f ms%s",
                                  msPerPicture, budgetMs,
                                  std::string_view(matnes::buildType) == "Debug" ? " (Debug build)" : "");
                } else if (measuredHz < matnes::FramePacer::slowDisplayHz) {
                    std::snprintf(text, sizeof text, "Display gives %.0f Hz; set it to 60 Hz (1080p60)", measuredHz);
                } else {
                    std::snprintf(text, sizeof text, "Presenting takes %.1f ms per refresh at %.0f Hz", presentMs,
                                  measuredHz);
                }
                slowWarning = text;
                if (swapEnd - lastSlowReport > 10) {
                    std::fprintf(stderr,
                                 "matnes: %s (speed %.3f, emulation %.1f ms/picture, present %.1f ms, display %.1f Hz "
                                 "measured / %.0f Hz mode, glFinish %s, build %s)\n",
                                 slowWarning.c_str(), rate / target, msPerPicture, presentMs, measuredHz, nominalHz,
                                 glFinishOn ? "on" : "off", matnes::buildType);
                    lastSlowReport = swapEnd;
                }
            } else if (slowSeconds == 0) {
                slowWarning.clear();
            }
            // glFinish that makes presenting miss refreshes is not worth its latency gain.
            if (!finishForced && glFinishOn && windowRefreshes > 20 && windowFinishMs / windowRefreshes > 2.0 &&
                presentMs > 1.1 * 1000.0 / nominalHz) {
                glFinishOn = false;
                std::fprintf(stderr,
                             "matnes: glFinish after the swap costs %.1f ms per refresh (present %.1f ms at %.0f Hz); "
                             "turned off (MATNES_GL_FINISH=1 keeps it)\n",
                             windowFinishMs / windowRefreshes, presentMs, nominalHz);
            }
            windowSwapMs = windowFinishMs = 0;
            windowRefreshes = 0;
            windowEmulateMs = 0;
            windowPictures = pictures;
            const double perRefresh = session.pacer().picturesPerRefresh();
            char display[64] = "";
            if (perRefresh >= 1.5) {
                std::snprintf(display, sizeof display, ": %.0f pictures per refresh%s", perRefresh,
                              session.blendPictures() ? ", blended" : "");
            }
            info = std::string(session.region() == matnes::Region::Pal ? "PAL" : "NTSC") + " machine " +
                   modeName(mode) + " | display " + std::to_string(measuredHz).substr(0, 5) + " Hz" + display +
                   " | speed " + std::to_string(rate / session.picturesPerSecond()).substr(0, 5);
            infoPictures = emulatedTotal;
            lastInfo = swapEnd;
            setTitle("");
        }
        if (swapEnd - swapStart < 0.002) SDL_Delay(1); // No vsync (e.g. offscreen): do not spin.
    }
}

} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::printf("matnes %s (%s)\n", matnes::version, matnes::buildType);
        return 0;
    }
    try {
        const Options options = parse(argc, argv);
        if (options.help) {
            printHelp();
            return 0;
        }
        if (options.audioDriver) setEnvironment("SDL_AUDIODRIVER", *options.audioDriver);
        if (options.audioDevice) setEnvironment("AUDIODEV", *options.audioDevice);
        if (options.videoDriver) setEnvironment("SDL_VIDEODRIVER", *options.videoDriver);
        return run(options);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "matnes: %s\n", error.what());
        return 1;
    }
}
