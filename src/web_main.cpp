#include "assembler_rom.h"
#include "chr_tiles.h"
#include "loadnes.h"
#include "png_indexed.h"
#include "checkpoints.h"
#include "debug_view.h"
#include "emulator_session.h"
#include "matnes_version.h"
#include "recording.h"
#include "rom_file.h"
#include "zip_reader.h"
#include "screen_renderer.h"
#include "web_demo_rom.h" // Generated: the embedded demo program's assembly source.

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <emscripten/html5_webgl.h>
#include <cstdio>
#include <array>
#include <exception>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

// The browser page only does I/O: it passes time, held buttons and ROM bytes
// in, and the C++ session emulates and draws. ROM files never leave the page.

namespace {

matnes::EmulatorSession session;
matnes::ScreenTestPattern pattern;
std::unique_ptr<matnes::ScreenRenderer> renderer;
const matnes::ScreenFrames *rendererSource = nullptr;
unsigned generation = 0;         // Bumped on every load/unload.
unsigned rendererGeneration = ~0u;
bool integerScale = true;
matnes::PixelMode pixelMode = matnes::PixelMode::Sharp;
bool spriteLimit = false; // Web default: all sprites drawn (drawing only).
EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = 0;
int screenWidth = 0;
int screenHeight = 0;
std::string error;
std::string renderError;
constexpr auto canvasSelector = "#screen";
constexpr unsigned maxRomSize = 8 * 1024 * 1024;
std::string debugText;               // Last text panel handed to JavaScript.
matnes::debugview::Image debugImage; // Last image panel handed to JavaScript.

const matnes::NesPpu *ppu() {
    return session.machine() ? dynamic_cast<const matnes::NesPpu *>(&session.machine()->ppuClock()) : nullptr;
}

// 0 = auto (board profile default), 1 = NTSC machine 60 Hz, 2 = PAL locked to
// the display, 3 = exact PAL 50 Hz, 4 = profile region at its own rate.
matnes::RegionMode regionMode(unsigned choice) {
    switch (choice) {
    case 1: return matnes::RegionMode::Hz60;
    case 2: return matnes::RegionMode::PalLocked;
    case 3: return matnes::RegionMode::Pal50;
    case 4: return matnes::RegionMode::Profile;
    default: return matnes::RegionMode::Auto;
    }
}

const char *draw() {
    if (!context || screenWidth <= 0 || screenHeight <= 0) return nullptr;
    try {
        if (emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS) {
            return "Could not activate the WebGL context";
        }
        const matnes::ScreenFrames *source = session.frames() ? session.frames() : &pattern.frames();
        if (!renderer || rendererSource != source || rendererGeneration != generation) {
            renderer.reset(); // The old picture source may be gone with the old machine.
            renderer = std::make_unique<matnes::ScreenRenderer>(*source);
            rendererSource = source;
            rendererGeneration = generation;
        }
        renderer->setIntegerScale(integerScale);
        renderer->setPixelMode(pixelMode);
        // Slow display (2+ pictures per refresh, e.g. a 30 Hz TV): mix the last two.
        renderer->setBlend(session.loaded() && session.blendPictures());
        renderer->draw(screenWidth, screenHeight);
        return nullptr;
    } catch (const std::exception &e) {
        renderError = e.what();
        return renderError.c_str();
    }
}

} // namespace

// WEBBDEMO menu catalog (see matnes_build_program below).
namespace {
enum class Board { Nrom16, Nrom32Vertical };
struct Program {
    const char *name;
    const char *about;
    const char *source;
    const char *chrPng; // nullptr: CHR comes from the program itself.
    Board board;
};
constexpr std::array programs{
    Program{"Rostbit", "Our own platformer: level 1, The Shaft, and the boss The Drill.",
            "/programs/game/rostbit.asm", "/programs/game/art/rostbit.png", Board::Nrom32Vertical},
    Program{"controller", "Shows the held buttons of both pads; B moves the square.",
            "/programs/tests/controller.asm", nullptr, Board::Nrom16},
    Program{"palette", "All 64 NES colours, one brightness row at a time.", "/programs/tests/palette.asm", nullptr,
            Board::Nrom16},
    Program{"background", "Tiles, attributes and nametables.", "/programs/tests/background.asm", nullptr, Board::Nrom16},
    Program{"scroll", "Smooth horizontal and vertical scrolling.", "/programs/tests/scroll.asm", nullptr, Board::Nrom16},
    Program{"sprites", "8×8 and 8×16, flipping, priority and the 8-per-line limit.", "/programs/tests/sprites.asm",
            nullptr, Board::Nrom16},
    Program{"sprite0", "Sprite 0 hit for a split screen.", "/programs/tests/sprite0.asm", nullptr, Board::Nrom16},
    Program{"apu", "Tones per sound channel and a short scale.", "/programs/tests/apu.asm", nullptr, Board::Nrom16},
    Program{"latency", "The screen turns white while A is held: measure the latency.", "/programs/tests/latency.asm",
            nullptr, Board::Nrom16},
    Program{"pal-ntsc", "Shows the measured picture rate and region.", "/programs/tests/pal-ntsc.asm",
            "/programs/tests/font.png", Board::Nrom16},
};
std::string programRom; // Last built iNES image handed to JavaScript.

std::string readFile(const char *path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error(std::string("missing ") + path);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}
} // namespace

extern "C" {

// Sizes the canvas drawing buffer and creates the WebGL 2 context once.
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
        auto created = emscripten_webgl_create_context(canvasSelector, &attributes);
        if (created <= 0) {
            // PI2: the renderer only needs the ES 2.0 subset, so WebGL 1 works too.
            attributes.majorVersion = 1;
            created = emscripten_webgl_create_context(canvasSelector, &attributes);
        }
        if (created <= 0) return "WebGL is unavailable";
        context = created;
    }
    int canvasWidth = 0, canvasHeight = 0;
    emscripten_get_canvas_element_size(canvasSelector, &canvasWidth, &canvasHeight);
    if ((width != canvasWidth || height != canvasHeight) &&
        emscripten_set_canvas_element_size(canvasSelector, width, height) != EMSCRIPTEN_RESULT_SUCCESS) {
        return "Could not resize the canvas";
    }
    screenWidth = width;
    screenHeight = height;
    return draw();
}

// One display refresh (requestAnimationFrame): emulate the due pictures, then
// draw the newest whole one. Returns pictures emulated, or -1 if the machine
// stopped (it is unloaded; matnes_error explains).
EMSCRIPTEN_KEEPALIVE int matnes_frame(double nowSeconds) {
    int pictures = 0;
    if (session.loaded()) {
        pictures = session.advance(nowSeconds);
        if (!session.loaded()) {
            error = session.error();
            pictures = -1;
        }
    } else {
        pattern.advance(matnes::ScreenTestPattern::Clock::now());
    }
    if (const char *failure = draw()) {
        renderError = failure;
    }
    return pictures;
}

// Emulation without drawing (Node smoke tests have no WebGL).
EMSCRIPTEN_KEEPALIVE int matnes_step_pictures(unsigned count) {
    unsigned done = 0;
    while (done < count && session.stepPicture()) ++done;
    if (!session.loaded()) error = session.error();
    return static_cast<int>(done);
}

// The last unpacked .nes (matnes_unpack_rom) and its file name's region.
static std::string unpacked; // Kept until the next unpack.
static matnes::cartrige::NameRegion unpackedRegion = matnes::cartrige::NameRegion::Unknown; // Its file name's region.

// choice: see regionMode().
EMSCRIPTEN_KEEPALIVE int matnes_load(const char *data, unsigned size, unsigned choice) {
    ++generation;
    error.clear();
    session.unload();
    if (!data || size < 16 || size > maxRomSize) {
        error = "Invalid ROM file size";
        return 0;
    }
    if (choice > 4) {
        error = "Invalid region choice";
        return 0;
    }
    session.setSpriteLimit(spriteLimit);
    // The file name's region applies to the bytes the last unpack produced.
    const bool fromUnpack = std::string_view(data, size) == unpacked;
    session.setNameRegion(fromUnpack ? unpackedRegion : matnes::cartrige::NameRegion::Unknown);
    if (!session.load({reinterpret_cast<const uint8_t *>(data), size}, regionMode(choice))) {
        error = session.error();
        return 0;
    }
    return 1;
}

// Zipped ROMs (rom_file.h, shared with the native tools). matnes_zip_entries:
// the .nes entries of a zip, one per line ("" for a plain .nes), or null with
// matnes_error() for a damaged or unsupported archive.
EMSCRIPTEN_KEEPALIVE const char *matnes_zip_entries(const char *data, unsigned size) {
    static std::string text;
    text.clear();
    error.clear();
    const std::string_view bytes(data, size);
    if (!matnes::zip::looksLikeZip(bytes)) return text.c_str();
    try {
        for (const auto &name : matnes::romfile::nesEntries(bytes)) text += name + "\n";
        return text.c_str();
    } catch (const std::exception &e) {
        error = e.what();
        return nullptr;
    }
}

// The .nes bytes of a file (plain, or the named/only entry of a zip). Returns
// their address (size: matnes_unpacked_size) or 0 with matnes_error().
EMSCRIPTEN_KEEPALIVE const char *matnes_unpack_rom(const char *data, unsigned size, const char *name, const char *entry) {
    error.clear();
    try {
        auto result = matnes::romfile::unpack(std::string(data, size), name ? name : "the file", entry ? entry : "");
        unpacked = std::move(result.bytes);
        unpackedRegion = result.nameRegion;
        return unpacked.data();
    } catch (const std::exception &e) {
        error = e.what();
        unpacked.clear();
        return nullptr;
    }
}
EMSCRIPTEN_KEEPALIVE unsigned matnes_unpacked_size() { return static_cast<unsigned>(unpacked.size()); }

// PRG+CHR CRC32 of a .nes file (per-game settings), or -1 if it does not parse.
EMSCRIPTEN_KEEPALIVE double matnes_rom_crc(const char *data, unsigned size) {
    try {
        std::istringstream input(std::string(data, size), std::ios::binary);
        return static_cast<double>(matnes::prgChrCrc32(matnes::cartrige::loadRom(input)));
    } catch (const std::exception &) {
        return -1;
    }
}

// Battery saves (docs/save-ram.md): the page keeps the bytes in IndexedDB keyed
// by the PRG+CHR CRC, loads them right after matnes_load*, and writes them back
// when matnes_battery_dirty() says the game changed its RAM.
// Slow displays: pictures per refresh (pacer) and the blend setting
// (0 auto, 1 off, 2 on; see BlendMode).
EMSCRIPTEN_KEEPALIVE double matnes_pictures_per_refresh() { return session.pacer().picturesPerRefresh(); }
EMSCRIPTEN_KEEPALIVE int matnes_blending() { return session.loaded() && session.blendPictures() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE void matnes_set_blend(int mode) {
    session.setBlend(mode == 2 ? matnes::BlendMode::On : mode == 1 ? matnes::BlendMode::Off : matnes::BlendMode::Auto);
}

EMSCRIPTEN_KEEPALIVE int matnes_has_battery() { return session.hasBatteryRam() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int matnes_battery_dirty() { return session.batteryRamDirty() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE const uint8_t *matnes_battery_ram() { return session.batteryRam().data(); }
EMSCRIPTEN_KEEPALIVE unsigned matnes_battery_size() { return static_cast<unsigned>(session.batteryRam().size()); }
EMSCRIPTEN_KEEPALIVE void matnes_battery_saved() { session.markBatteryRamSaved(); }
// 1 when the bytes fit the board's battery RAM and were copied in.
EMSCRIPTEN_KEEPALIVE int matnes_load_battery(const uint8_t *data, unsigned size) {
    return data && session.loadBatteryRam(std::span<const uint8_t>(data, size)) ? 1 : 0;
}

// 1 when the .nes is a mapper 69 dump the profile table does not know: the page
// asks for the board and region and loads with matnes_load_explicit.
EMSCRIPTEN_KEEPALIVE int matnes_needs_board_choice(const char *data, unsigned size) {
    return data && matnes::romfile::needsBoardChoice(std::string_view(data, size)) ? 1 : 0;
}

// Explicit board profile (board: 0 NROM, 1 FME-7, 2 Sunsoft 5B; region: 0 NTSC,
// 1 PAL) for dumps the profile table cannot identify, e.g. own FME-7 programs.
EMSCRIPTEN_KEEPALIVE int matnes_load_explicit(const char *data, unsigned size, unsigned board, unsigned region) {
    ++generation;
    error.clear();
    session.unload();
    if (!data || size < 16 || size > maxRomSize || board > 2 || region > 1) {
        error = "Invalid ROM size, board or region";
        return 0;
    }
    try {
        std::istringstream input(std::string(data, size), std::ios::binary);
        const matnes::BoardType type = board == 2   ? matnes::BoardType::Sunsoft5b
                                       : board == 1 ? matnes::BoardType::Fme7
                                                    : matnes::BoardType::Nrom;
        matnes::ExplicitProfile profile{type,
                                        region == 1 ? matnes::Region::Pal : matnes::Region::Ntsc, std::nullopt,
                                        std::nullopt};
        if (session.load(matnes::cartrige::loadRom(input), profile)) return 1;
        error = session.error();
    } catch (const std::exception &e) {
        error = e.what();
    }
    return 0;
}

// Side-effect-free CPU view of any address (-1 where nothing answers).
EMSCRIPTEN_KEEPALIVE int matnes_peek(unsigned address) {
    if (!session.loaded() || address > 0xffff) return -1;
    const auto value = session.machine()->peek(static_cast<uint16_t>(address));
    return value ? *value : -1;
}

// WEBBDEMO: the embedded own program (CC0), assembled here at start.
EMSCRIPTEN_KEEPALIVE int matnes_load_demo(unsigned choice) {
    ++generation;
    error.clear();
    session.unload();
    try {
        std::istringstream source(matnes::webDemoSource);
        session.setSpriteLimit(spriteLimit);
        if (session.load(matnes::assembleNrom(source), regionMode(choice))) return 1;
        error = session.error();
    } catch (const std::exception &e) {
        error = e.what();
    }
    return 0;
}

// WEBBDEMO menu: own programs embedded as sources under /programs (see
// CMakeLists.txt) and assembled here, the same way as matnes-asm and
// matnes-png2chr build them. Rostbit is all rights reserved; the TROM test
// programs are CC0. (TROM fme7 needs an explicit board profile and is left out.)

EMSCRIPTEN_KEEPALIVE unsigned matnes_program_count() { return programs.size(); }
EMSCRIPTEN_KEEPALIVE const char *matnes_program_name(unsigned index) {
    return index < programs.size() ? programs[index].name : "";
}
EMSCRIPTEN_KEEPALIVE const char *matnes_program_about(unsigned index) {
    return index < programs.size() ? programs[index].about : "";
}
// Assembles program `index`; the iNES bytes stay valid until the next call.
// Returns their address (size in matnes_program_size), or 0 with an error.
EMSCRIPTEN_KEEPALIVE const uint8_t *matnes_build_program(unsigned index) {
    error.clear();
    programRom.clear();
    try {
        if (index >= programs.size()) throw std::invalid_argument("no such program");
        const Program &program = programs[index];
        std::string chr;
        if (program.chrPng) chr = matnes::encodeChr(matnes::decodeIndexedPng(readFile(program.chrPng)));
        std::ifstream input(program.source);
        if (!input) throw std::runtime_error(std::string("missing ") + program.source);
        matnes::NromLayout layout;
        layout.prgKiB = program.board == Board::Nrom32Vertical ? 32 : 16;
        layout.verticalMirroring = program.board == Board::Nrom32Vertical;
        if (program.chrPng) layout.chrData = chr;
        const auto image = matnes::assembleProgram(input, matnes::nromPrgStart(layout), program.source);
        const matnes::cartrige::RomData rom = matnes::buildNrom(image, layout);
        std::ostringstream out;
        if (!matnes::cartrige::saveRom(rom, out)) throw std::runtime_error("could not write the ROM");
        programRom = out.str();
        return reinterpret_cast<const uint8_t *>(programRom.data());
    } catch (const std::exception &e) {
        error = e.what();
        return nullptr;
    }
}
EMSCRIPTEN_KEEPALIVE unsigned matnes_program_size() { return programRom.size(); }

EMSCRIPTEN_KEEPALIVE void matnes_unload() {
    ++generation;
    session.unload();
}
EMSCRIPTEN_KEEPALIVE void matnes_set_buttons(unsigned port, unsigned mask) {
    session.setButtons(port, static_cast<uint8_t>(mask));
}
EMSCRIPTEN_KEEPALIVE void matnes_set_paused(int paused) { session.setPaused(paused != 0); }
EMSCRIPTEN_KEEPALIVE void matnes_reset() { session.reset(); }
EMSCRIPTEN_KEEPALIVE int matnes_loaded() { return session.loaded() ? 1 : 0; }
// Region the loaded machine runs: 0 = NTSC, 1 = PAL, -1 = nothing loaded.
EMSCRIPTEN_KEEPALIVE int matnes_region() {
    if (!session.loaded()) return -1;
    return session.region() == matnes::Region::Pal ? 1 : 0;
}
// Resolved mode: 1 = NTSC 60 Hz, 2 = PAL locked, 3 = exact PAL, 4 = profile, -1 none.
EMSCRIPTEN_KEEPALIVE int matnes_mode() {
    if (!session.loaded()) return -1;
    switch (session.mode()) {
    case matnes::RegionMode::Hz60: return 1;
    case matnes::RegionMode::PalLocked: return 2;
    case matnes::RegionMode::Pal50: return 3;
    case matnes::RegionMode::Profile: return 4;
    default: return 0;
    }
}
EMSCRIPTEN_KEEPALIVE double matnes_pictures_per_second() { return session.loaded() ? session.picturesPerSecond() : 0; }
EMSCRIPTEN_KEEPALIVE double matnes_picture_number() { return static_cast<double>(session.pictureNumber()); }
EMSCRIPTEN_KEEPALIVE unsigned matnes_read_ram(unsigned address) {
    return session.loaded() && address < 0x800 ? session.machine()->peek(static_cast<uint16_t>(address)).value_or(0) : 0;
}
// Sum of the last published picture's RGB bytes (smoke test: non-empty picture).
EMSCRIPTEN_KEEPALIVE double matnes_picture_checksum() {
    const auto *frames = session.frames();
    if (!frames) return 0;
    double sum = 0;
    for (const auto &pixel : frames->completed()) sum += pixel[0] + pixel[1] + pixel[2];
    return sum;
}
EMSCRIPTEN_KEEPALIVE const char *matnes_version() { return matnes::version; }
EMSCRIPTEN_KEEPALIVE const char *matnes_build_type() { return matnes::buildType; }

// PI2: the WebGL context in use ("WebGL 2.0 (OpenGL ES 3.0 ...)" or WebGL 1),
// empty before the first matnes_draw_screen.
EMSCRIPTEN_KEEPALIVE const char *matnes_gl_description() {
    static std::string text;
    text.clear();
    if (context && emscripten_webgl_make_context_current(context) == EMSCRIPTEN_RESULT_SUCCESS) {
        text = matnes::ScreenRenderer::contextDescription();
    }
    return text.c_str();
}
EMSCRIPTEN_KEEPALIVE void matnes_set_integer_scale(int integer) { integerScale = integer != 0; }
// Pixel smoothing: 0 sharp, 1 rounded (MMPX), 2 smooth (2xBR); see pixel_scaler.h.
EMSCRIPTEN_KEEPALIVE void matnes_set_pixels(int mode) {
    pixelMode = mode == 1 ? matnes::PixelMode::Rounded : mode == 2 ? matnes::PixelMode::Smooth : matnes::PixelMode::Sharp;
}
// 1 = hardware 8 sprites per line, 0 = all sprites (drawing only; CPU-visible
// behaviour is always the hardware's). Kept for later loads too.
EMSCRIPTEN_KEEPALIVE void matnes_set_sprite_limit(int hardware) {
    spriteLimit = hardware != 0;
    session.setSpriteLimit(spriteLimit);
}
EMSCRIPTEN_KEEPALIVE int matnes_sprite_limit() { return session.spriteLimit() ? 1 : 0; }
// LAT: run-ahead 0..2 pictures (kept across loads).
EMSCRIPTEN_KEEPALIVE void matnes_set_run_ahead(int pictures) { session.setRunAhead(pictures); }
EMSCRIPTEN_KEEPALIVE const char *matnes_description() { return session.description().c_str(); }
EMSCRIPTEN_KEEPALIVE const char *matnes_error() { return error.c_str(); }
EMSCRIPTEN_KEEPALIVE const char *matnes_render_error() { return renderError.c_str(); }

// ---- ST3: quick slots, rewind and recordings (files never leave the page) ---
std::string recordingText;

EMSCRIPTEN_KEEPALIVE int matnes_save_slot(int slot) { return session.saveSlot(slot) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int matnes_load_slot(int slot) { return session.loadSlot(slot) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE unsigned matnes_slot_size(int slot) {
    const std::string *state = session.slotState(slot);
    return state ? static_cast<unsigned>(state->size()) : 0;
}
EMSCRIPTEN_KEEPALIVE const char *matnes_slot_data(int slot) {
    const std::string *state = session.slotState(slot);
    return state ? state->data() : nullptr;
}
// Upload: stores the bytes in `slot` and loads them; a bad file changes nothing.
EMSCRIPTEN_KEEPALIVE int matnes_import_slot(int slot, const char *data, unsigned size) {
    if (!data) return 0;
    if (session.importSlot(slot, std::string(data, size))) return 1;
    error = session.error();
    return 0;
}
EMSCRIPTEN_KEEPALIVE int matnes_rewind_step() { return session.rewindStep() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE unsigned matnes_rewind_depth() { return static_cast<unsigned>(session.rewindDepth()); }
EMSCRIPTEN_KEEPALIVE int matnes_start_recording() { return session.startRecording() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int matnes_recording() { return session.recording() ? 1 : 0; }
// Returns the .mnr text ("" if nothing was recording).
EMSCRIPTEN_KEEPALIVE const char *matnes_stop_recording() {
    recordingText = session.stopRecording().value_or("");
    return recordingText.c_str();
}
EMSCRIPTEN_KEEPALIVE int matnes_play_recording(const char *text, unsigned size) {
    try {
        std::istringstream input(std::string(text, size));
        if (session.play(matnes::parseRecording(input))) return 1;
        error = session.error();
    } catch (const std::exception &e) {
        error = e.what();
    }
    return 0;
}
EMSCRIPTEN_KEEPALIVE int matnes_playing() { return session.playing() ? 1 : 0; }

// ---- G: replay with checkpoints on the embedded demo, for native/WASM
// comparison (same text as `matnes-check replay`).
std::string replayText;
EMSCRIPTEN_KEEPALIVE const char *matnes_replay_demo(const char *recording, unsigned recordingSize,
                                                    const char *checkpointList, unsigned checkpointSize) {
    try {
        std::istringstream source(matnes::webDemoSource);
        std::istringstream recordingText(std::string(recording, recordingSize));
        std::istringstream checkpointText(std::string(checkpointList, checkpointSize));
        const auto parsed = matnes::parseRecording(recordingText);
        matnes::Machine machine(matnes::assembleNrom(source), parsed.region);
        replayText = matnes::checkpoints::replay(machine, parsed, matnes::checkpoints::parseCheckpoints(checkpointText)).text;
    } catch (const std::exception &e) {
        replayText = std::string("error: ") + e.what();
    }
    return replayText.c_str();
}

// Same for any ROM (the owner's private dumps via tools/replay-wasm.cjs).
EMSCRIPTEN_KEEPALIVE const char *matnes_replay_rom(const char *rom, unsigned romSize, const char *recording,
                                                   unsigned recordingSize, const char *checkpointList,
                                                   unsigned checkpointSize) {
    try {
        std::istringstream romBytes(std::string(rom, romSize), std::ios::binary);
        std::istringstream recordingText(std::string(recording, recordingSize));
        std::istringstream checkpointText(std::string(checkpointList, checkpointSize));
        const auto parsed = matnes::parseRecording(recordingText);
        matnes::Machine machine(matnes::cartrige::loadRom(romBytes), parsed.region);
        replayText = matnes::checkpoints::replay(machine, parsed, matnes::checkpoints::parseCheckpoints(checkpointText)).text;
    } catch (const std::exception &e) {
        replayText = std::string("error: ") + e.what();
    }
    return replayText.c_str();
}

// ---- E4 audio: the page starts WebAudio after a user gesture ----------------
EMSCRIPTEN_KEEPALIVE void matnes_set_audio_rate(unsigned sampleRate) { session.setAudioRate(sampleRate); }
EMSCRIPTEN_KEEPALIVE unsigned matnes_audio_available() { return static_cast<unsigned>(session.audioAvailable()); }
// Copies up to `count` mono float samples to `out`; returns real samples.
EMSCRIPTEN_KEEPALIVE unsigned matnes_read_audio(float *out, unsigned count) {
    return static_cast<unsigned>(session.readAudio({out, count}));
}
EMSCRIPTEN_KEEPALIVE void matnes_set_audio_backlog(unsigned queued, unsigned target) {
    session.setAudioBacklog(queued, target);
}
EMSCRIPTEN_KEEPALIVE double matnes_audio_peak() { return session.audio() ? session.audio()->peak() : 0.0; }
EMSCRIPTEN_KEEPALIVE double matnes_audio_rate_adjust() { return session.audio() ? session.audio()->rateAdjust() : 1.0; }

// ---- DBG2 side panel: read-only views, single steps and RAM search ----------

EMSCRIPTEN_KEEPALIVE void matnes_set_debugging(int enabled) { session.setDebugging(enabled != 0); }
EMSCRIPTEN_KEEPALIVE int matnes_step_instruction() {
    const bool ok = session.stepInstruction();
    if (!ok) error = session.error();
    return ok ? 1 : 0;
}

// which: 0 CPU, 1 PPU registers, 2 OAM, 3 mapper, 4 APU, 5 RAM (changed bytes
// since the previous picture in [..]), 6 debug port output.
EMSCRIPTEN_KEEPALIVE const char *matnes_debug_text(unsigned which) {
    namespace dv = matnes::debugview;
    debugText.clear();
    const matnes::Machine *machine = session.machine();
    if (!machine) return debugText.c_str();
    switch (which) {
    case 0: debugText = dv::cpuText(*machine); break;
    case 1: debugText = dv::ppuText(*ppu()); break;
    case 2: debugText = dv::oamText(*ppu()); break;
    case 3: debugText = dv::mapperText(*machine); break;
    case 4: debugText = dv::apuText(*machine); break;
    case 5: {
        const auto now = dv::readRam(*machine);
        debugText = dv::ramText(now, session.debugging() ? &session.previousRam() : nullptr);
        break;
    }
    case 6: debugText = session.debugPortText(); break;
    default: break;
    }
    return debugText.c_str();
}

// which: 0 pattern tables (param = palette 0..7), 1 nametables, 2 palette.
// Returns a pointer to RGBA bytes; size via matnes_debug_image_width/height.
EMSCRIPTEN_KEEPALIVE const uint8_t *matnes_debug_image(unsigned which, unsigned param) {
    namespace dv = matnes::debugview;
    debugImage = {};
    if (const auto *p = ppu()) {
        if (which == 0) debugImage = dv::patternTables(*p, static_cast<uint8_t>(param));
        if (which == 1) debugImage = dv::nametables(*p);
        if (which == 2) debugImage = dv::paletteSwatches(*p, 16);
    }
    return debugImage.rgba.data();
}
EMSCRIPTEN_KEEPALIVE int matnes_debug_image_width() { return debugImage.width; }
EMSCRIPTEN_KEEPALIVE int matnes_debug_image_height() { return debugImage.height; }

EMSCRIPTEN_KEEPALIVE int matnes_search_start() {
    if (!session.machine()) return 0;
    session.ramSearch().start(matnes::debugview::readRam(*session.machine()));
    return static_cast<int>(session.ramSearch().candidates().size());
}
// kind: 0 changed, 1 unchanged, 2 increased, 3 decreased, 4 equals value.
EMSCRIPTEN_KEEPALIVE int matnes_search_filter(unsigned kind, unsigned value) {
    using Filter = matnes::debugview::RamSearch::Filter;
    static constexpr Filter filters[] = {Filter::Changed, Filter::Unchanged, Filter::Increased, Filter::Decreased,
                                         Filter::Equals};
    if (!session.machine() || kind > 4) return -1;
    session.ramSearch().filter(matnes::debugview::readRam(*session.machine()), filters[kind],
                               static_cast<uint8_t>(value));
    return static_cast<int>(session.ramSearch().candidates().size());
}
// First 64 candidates as "ADDR=VALUE" lines, then the locks as "ADDR:=VALUE".
EMSCRIPTEN_KEEPALIVE const char *matnes_search_results() {
    debugText.clear();
    if (!session.machine()) return debugText.c_str();
    char line[24];
    std::size_t shown = 0;
    for (uint16_t address : session.ramSearch().candidates()) {
        if (++shown > 64) break;
        std::snprintf(line, sizeof line, "%04X=%02X\n", address, session.machine()->peek(address).value_or(0));
        debugText += line;
    }
    for (const auto &[address, value] : session.ramSearch().locks()) {
        std::snprintf(line, sizeof line, "%04X:=%02X (locked)\n", address, value);
        debugText += line;
    }
    return debugText.c_str();
}
EMSCRIPTEN_KEEPALIVE void matnes_lock(unsigned address, unsigned value) {
    session.ramSearch().lock(static_cast<uint16_t>(address), static_cast<uint8_t>(value));
}
EMSCRIPTEN_KEEPALIVE void matnes_unlock(unsigned address) { session.ramSearch().unlock(static_cast<uint16_t>(address)); }

} // extern "C"
