// LR1: matnes as a libretro core for RetroArch. A thin layer over
// EmulatorSession, the same code as the native and web frontends:
// retro_run steps exactly one picture, video is the session's picture as
// XRGB8888, audio the session's PCM (same mixer, int16 stereo), input the
// libretro joypads, savestates the ST1 bytes.
#include "libretro.h"

#include "emulator_session.h"
#include "rom_file.h"
#include "loadnes.h"
#include "savestate.h"
#include "timing_profile.h"
#include "recording.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace matnes;

constexpr unsigned sampleRate = 48000;
// Serialized form: u32 length, the ST1 bytes, zero padding up to a fixed
// size (libretro wants a size that does not change during a session).
constexpr std::size_t serializeSlack = 64 * 1024;

retro_environment_t environment = nullptr;
retro_video_refresh_t videoRefresh = nullptr;
retro_audio_sample_t audioSample = nullptr;
retro_audio_sample_batch_t audioBatch = nullptr;
retro_input_poll_t inputPoll = nullptr;
retro_input_state_t inputState = nullptr;
retro_log_printf_t logPrintf = nullptr;

struct Core {
    EmulatorSession session;
    std::vector<uint8_t> rom;
    std::array<uint32_t, ScreenFrames::width * ScreenFrames::height> video{};
    std::vector<float> pcm;
    std::vector<int16_t> stereo;
    std::size_t serializeSize = 0;
    RegionMode requested = RegionMode::Auto;
};
std::unique_ptr<Core> core;

void log(retro_log_level level, const char *format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (logPrintf) logPrintf(level, "[matnes] %s\n", text);
    else std::fprintf(stderr, "[matnes] %s\n", text);
}

const char *variable(const char *key) {
    retro_variable var{key, nullptr};
    if (environment && environment(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value) return var.value;
    return nullptr;
}

RegionMode modeOption() {
    const char *value = variable("matnes_region");
    if (!value) return RegionMode::Auto;
    const std::string v = value;
    if (v == "60 Hz (NTSC machine)") return RegionMode::Hz60;
    if (v == "PAL locked to 60 Hz") return RegionMode::PalLocked;
    if (v == "PAL 50 Hz") return RegionMode::Pal50;
    return RegionMode::Auto;
}

void applyOptions() {
    if (!core) return;
    if (const char *value = variable("matnes_sprite_limit")) core->session.setSpriteLimit(std::string(value) != "off");
    if (const char *value = variable("matnes_expansion_level")) core->session.setExpansionLevel(std::strtof(value, nullptr));
}

// Declared frame rate and sample rate. PAL locked runs PAL pictures at the
// display's 60 Hz: the sample rate is raised by the same factor so the
// frontend's resampler plays the audio at that speed, as the native
// frontend does.
retro_system_timing timing() {
    const auto *machine = core && core->session.loaded() ? core->session.mutableMachine() : nullptr;
    const double emulated = machine ? picturesPerSecond(machine->timing()) : 60.0988;
    if (core && core->session.mode() == RegionMode::PalLocked) return {60.0, sampleRate * 60.0 / emulated};
    return {emulated, static_cast<double>(sampleRate)};
}

void declareOptions() {
    static const retro_variable variables[] = {
        {"matnes_region", "Region and speed (applies on restart); Auto|60 Hz (NTSC machine)|PAL locked to 60 Hz|PAL 50 Hz"},
        {"matnes_sprite_limit", "Sprite limit; hardware|off"},
        {"matnes_expansion_level", "Expansion audio level (Sunsoft 5B); 1.0|0.0|0.25|0.5|0.75|1.25|1.5|1.75|2.0"},
        {nullptr, nullptr},
    };
    environment(RETRO_ENVIRONMENT_SET_VARIABLES, const_cast<retro_variable *>(variables));
}

void declareInputs() {
    static const retro_input_descriptor descriptors[] = {
#define PAD(port)                                                                         \
    {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "D-Pad Left"},           \
    {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "D-Pad Up"},               \
    {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "D-Pad Down"},           \
    {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right"},         \
    {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "B"},                       \
    {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "A"},                       \
    {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "Select"},             \
    {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start"}
        PAD(0), PAD(1),
#undef PAD
        {0, 0, 0, 0, nullptr},
    };
    environment(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, const_cast<retro_input_descriptor *>(descriptors));
}

void declareMemoryMap() {
    auto *machine = core->session.mutableMachine();
    if (!machine) return;
    static retro_memory_descriptor descriptors[1];
    descriptors[0] = {};
    descriptors[0].flags = RETRO_MEMDESC_SYSTEM_RAM;
    descriptors[0].ptr = machine->systemRam().data();
    descriptors[0].start = 0x0000;
    descriptors[0].select = 0xe000; // $0000-$1FFF: four mirrors of 2 KiB.
    descriptors[0].len = machine->systemRam().size();
    static retro_memory_map map{descriptors, 1};
    environment(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map);
}

uint8_t readPad(unsigned port) {
    static constexpr std::array<std::pair<unsigned, uint8_t>, 8> map = {{
        {RETRO_DEVICE_ID_JOYPAD_A, button::a},
        {RETRO_DEVICE_ID_JOYPAD_B, button::b},
        {RETRO_DEVICE_ID_JOYPAD_SELECT, button::select},
        {RETRO_DEVICE_ID_JOYPAD_START, button::start},
        {RETRO_DEVICE_ID_JOYPAD_UP, button::up},
        {RETRO_DEVICE_ID_JOYPAD_DOWN, button::down},
        {RETRO_DEVICE_ID_JOYPAD_LEFT, button::left},
        {RETRO_DEVICE_ID_JOYPAD_RIGHT, button::right},
    }};
    uint8_t mask = 0;
    for (const auto &[id, bit] : map) {
        if (inputState(port, RETRO_DEVICE_JOYPAD, 0, id)) mask = static_cast<uint8_t>(mask | bit);
    }
    // A pad cannot press opposite directions; NES games can misbehave on it.
    if ((mask & (button::up | button::down)) == (button::up | button::down)) mask = static_cast<uint8_t>(mask & ~(button::up | button::down));
    if ((mask & (button::left | button::right)) == (button::left | button::right)) mask = static_cast<uint8_t>(mask & ~(button::left | button::right));
    return mask;
}

void sendVideo() {
    const ScreenFrames *frames = core->session.frames();
    if (!frames) {
        videoRefresh(nullptr, ScreenFrames::width, ScreenFrames::height, ScreenFrames::width * sizeof(uint32_t));
        return;
    }
    const auto &pixels = frames->completed();
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const auto &p = pixels[i];
        core->video[i] = (uint32_t{p[0]} << 16) | (uint32_t{p[1]} << 8) | uint32_t{p[2]};
    }
    videoRefresh(core->video.data(), ScreenFrames::width, ScreenFrames::height, ScreenFrames::width * sizeof(uint32_t));
}

void sendAudio() {
    const std::size_t available = core->session.audioAvailable();
    core->pcm.resize(available);
    const std::size_t n = core->session.readAudio(core->pcm);
    core->stereo.resize(2 * n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto s = static_cast<int16_t>(std::lround(std::clamp(core->pcm[i], -1.0f, 1.0f) * 32767.0f));
        core->stereo[2 * i] = s;
        core->stereo[2 * i + 1] = s;
    }
    for (std::size_t done = 0; done < n;) done += audioBatch(core->stereo.data() + 2 * done, n - done);
}
} // namespace

RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }

RETRO_API void retro_set_environment(retro_environment_t cb) {
    environment = cb;
    bool noGame = false;
    cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &noGame);
    retro_log_callback logging{};
    if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging)) logPrintf = logging.log;
    declareOptions();
}
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { videoRefresh = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { audioSample = cb; }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audioBatch = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { inputPoll = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { inputState = cb; }

RETRO_API void retro_init(void) { core = std::make_unique<Core>(); }
RETRO_API void retro_deinit(void) { core.reset(); }

RETRO_API void retro_get_system_info(retro_system_info *info) {
    std::memset(info, 0, sizeof *info);
    info->library_name = "matnes";
    info->library_version = matnes::emulatorVersion;
    info->valid_extensions = "nes";
    info->need_fullpath = false;
    info->block_extract = false;
}

RETRO_API void retro_get_system_av_info(retro_system_av_info *info) {
    std::memset(info, 0, sizeof *info);
    info->geometry = {ScreenFrames::width, ScreenFrames::height, ScreenFrames::width, ScreenFrames::height, 4.0f / 3.0f};
    info->timing = timing();
}

RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}

RETRO_API void retro_reset(void) {
    if (core) core->session.reset();
}

RETRO_API void retro_run(void) {
    bool updated = false;
    if (environment(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) applyOptions();
    inputPoll();
    for (unsigned port = 0; port < 2; ++port) core->session.setButtons(port, readPad(port));
    if (!core->session.stepPicture()) log(RETRO_LOG_ERROR, "%s", core->session.error().c_str());
    sendVideo();
    sendAudio();
}

RETRO_API bool retro_load_game(const retro_game_info *game) {
    if (!game || !game->data) return false;
    retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    if (!environment(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
        log(RETRO_LOG_ERROR, "the frontend does not support XRGB8888");
        return false;
    }
    declareInputs();
    const auto *bytes = static_cast<const uint8_t *>(game->data);
    core->rom.assign(bytes, bytes + game->size);
    core->requested = modeOption();
    core->session.setAudioRate(sampleRate);
    // "(Europe)" etc. in the file name, for headers without a region.
    core->session.setNameRegion(game->path ? matnes::romfile::regionFromName(game->path)
                                           : matnes::cartrige::NameRegion::Unknown);
    applyOptions();
    if (!core->session.load(core->rom, core->requested)) {
        log(RETRO_LOG_ERROR, "%s", core->session.error().c_str());
        return false;
    }
    log(RETRO_LOG_INFO, "loaded, mode %s", regionModeName(core->session.mode()));
    declareMemoryMap();
    core->serializeSize = 4 + saveMachineState(*core->session.mutableMachine()).size() + serializeSlack;
    return true;
}

RETRO_API bool retro_load_game_special(unsigned, const retro_game_info *, size_t) { return false; }

RETRO_API void retro_unload_game(void) {
    if (!core) return;
    core->session.unload();
    core->rom.clear();
}

RETRO_API unsigned retro_get_region(void) {
    const auto *machine = core && core->session.loaded() ? core->session.mutableMachine() : nullptr;
    return machine && machine->timing().region == Region::Pal ? RETRO_REGION_PAL : RETRO_REGION_NTSC;
}

RETRO_API size_t retro_serialize_size(void) { return core ? core->serializeSize : 0; }

RETRO_API bool retro_serialize(void *data, size_t size) {
    if (!core || !core->session.loaded()) return false;
    const std::string state = saveMachineState(*core->session.mutableMachine());
    if (4 + state.size() > size) return false;
    auto *out = static_cast<uint8_t *>(data);
    const auto length = static_cast<uint32_t>(state.size());
    for (unsigned i = 0; i < 4; ++i) out[i] = static_cast<uint8_t>(length >> (8 * i));
    std::memcpy(out + 4, state.data(), state.size());
    std::memset(out + 4 + state.size(), 0, size - 4 - state.size());
    return true;
}

RETRO_API bool retro_unserialize(const void *data, size_t size) {
    if (!core || !core->session.loaded() || size < 4) return false;
    const auto *in = static_cast<const uint8_t *>(data);
    uint32_t length = 0;
    for (unsigned i = 0; i < 4; ++i) length |= uint32_t{in[i]} << (8 * i);
    if (length > size - 4) return false;
    try {
        loadMachineState(*core->session.mutableMachine(), std::string_view(reinterpret_cast<const char *>(in + 4), length));
    } catch (const std::exception &e) {
        log(RETRO_LOG_WARN, "savestate refused: %s", e.what());
        return false;
    }
    return true;
}

RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned, bool, const char *) {}

// SYSTEM_RAM: the 2 KiB internal RAM. SAVE_RAM: battery-backed work RAM
// only (the frontend keeps it as .srm), none for boards without a battery.
RETRO_API void *retro_get_memory_data(unsigned id) {
    if (!core || !core->session.loaded()) return nullptr;
    auto *machine = core->session.mutableMachine();
    if (id == RETRO_MEMORY_SYSTEM_RAM) return machine->systemRam().data();
    if (id == RETRO_MEMORY_SAVE_RAM && machine->cartridge().hasBatteryRam()) return machine->mutableCartridge().mutableWorkRam().data();
    return nullptr;
}

RETRO_API size_t retro_get_memory_size(unsigned id) {
    if (!core || !core->session.loaded()) return 0;
    auto *machine = core->session.mutableMachine();
    if (id == RETRO_MEMORY_SYSTEM_RAM) return machine->systemRam().size();
    if (id == RETRO_MEMORY_SAVE_RAM && machine->cartridge().hasBatteryRam()) return machine->cartridge().batteryRam().size();
    return 0;
}
