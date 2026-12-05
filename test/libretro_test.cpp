// LR1: drives the built matnes_libretro shared library like a frontend:
// dlopen, environment callbacks, load the example ROM, run, serialize.
#include "libretro.h"
#include "mls-unit-test/unittest.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {
struct Host {
    std::map<std::string, std::string> variables; // Values the "user" picked.
    std::vector<std::string> declared;            // Option keys the core declared.
    bool memoryMap = false;
    unsigned width = 0, height = 0;
    std::size_t pitch = 0;
    uint64_t videoHash = 0;
    std::size_t samples = 0;
    unsigned pads = 0; // Joypad button bits reported for port 0.
};
Host host;

bool environment(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *static_cast<retro_pixel_format *>(data) == RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_SET_VARIABLES:
        for (auto *v = static_cast<const retro_variable *>(data); v->key; ++v) host.declared.push_back(v->key);
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto *v = static_cast<retro_variable *>(data);
        const auto it = host.variables.find(v->key);
        v->value = it == host.variables.end() ? nullptr : it->second.c_str();
        return it != host.variables.end();
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *static_cast<bool *>(data) = false; return true;
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: host.memoryMap = true; return true;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS: return true;
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME: return true;
    default: return false;
    }
}
void video(const void *data, unsigned width, unsigned height, size_t pitch) {
    host.width = width;
    host.height = height;
    host.pitch = pitch;
    uint64_t hash = 1469598103934665603ull;
    if (data) {
        const auto *bytes = static_cast<const uint8_t *>(data);
        for (std::size_t i = 0; i < pitch * height; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
    }
    host.videoHash = hash;
}
void sample(int16_t, int16_t) {}
size_t batch(const int16_t *, size_t frames) {
    host.samples += frames;
    return frames;
}
void poll() {}
int16_t state(unsigned port, unsigned device, unsigned, unsigned id) {
    return port == 0 && device == RETRO_DEVICE_JOYPAD && ((host.pads >> id) & 1u);
}

#ifdef _WIN32
struct Core {
    HMODULE handle = LoadLibraryA(MATNES_LIBRETRO_PATH);
    template <typename F> F fn(const char *name) {
        return reinterpret_cast<F>(reinterpret_cast<void *>(GetProcAddress(handle, name)));
    }
    ~Core() {
        if (handle) FreeLibrary(handle);
    }
};
#else
struct Core {
    void *handle = dlopen(MATNES_LIBRETRO_PATH, RTLD_NOW | RTLD_LOCAL);
    template <typename F> F fn(const char *name) { return reinterpret_cast<F>(dlsym(handle, name)); }
    ~Core() {
        if (handle) dlclose(handle);
    }
};
#endif

std::vector<uint8_t> exampleRom() {
    std::ifstream in(MATNES_EXAMPLE_ROM, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
} // namespace

TEST_SUIT_BEGIN(Libretro)

TEST_CASE("The core loads a ROM, runs pictures with video and audio, serializes and maps RAM") {
    Core core;
    ASSERT_TRUE(core.handle != nullptr);
    EXPECT_EQ(core.fn<unsigned (*)()>("retro_api_version")(), static_cast<unsigned>(RETRO_API_VERSION));
    core.fn<void (*)(retro_environment_t)>("retro_set_environment")(environment);
    core.fn<void (*)(retro_video_refresh_t)>("retro_set_video_refresh")(video);
    core.fn<void (*)(retro_audio_sample_t)>("retro_set_audio_sample")(sample);
    core.fn<void (*)(retro_audio_sample_batch_t)>("retro_set_audio_sample_batch")(batch);
    core.fn<void (*)(retro_input_poll_t)>("retro_set_input_poll")(poll);
    core.fn<void (*)(retro_input_state_t)>("retro_set_input_state")(state);
    EXPECT_EQ(host.declared.size(), 3u);
    core.fn<void (*)()>("retro_init")();

    retro_system_info info{};
    core.fn<void (*)(retro_system_info *)>("retro_get_system_info")(&info);
    EXPECT_TRUE(std::string(info.library_name) == "matnes");
    EXPECT_TRUE(std::string(info.valid_extensions) == "nes");

    const auto rom = exampleRom();
    ASSERT_TRUE(!rom.empty());
    retro_game_info game{nullptr, rom.data(), rom.size(), nullptr};
    const auto load = core.fn<bool (*)(const retro_game_info *)>("retro_load_game");
    const auto unload = core.fn<void (*)()>("retro_unload_game");
    const auto run = core.fn<void (*)()>("retro_run");
    const auto avInfo = core.fn<void (*)(retro_system_av_info *)>("retro_get_system_av_info");
    ASSERT_TRUE(load(&game));
    EXPECT_TRUE(host.memoryMap);

    retro_system_av_info av{};
    avInfo(&av);
    EXPECT_EQ(av.geometry.base_width, 256u);
    EXPECT_EQ(av.geometry.base_height, 240u);
    EXPECT_TRUE(std::abs(av.timing.fps - 60.0988) < 0.001);
    EXPECT_TRUE(av.timing.sample_rate == 48000.0);

    run(); // The first picture after power-on is short (it starts at the pre-render line).
    host.samples = 0;
    for (int i = 0; i < 60; ++i) run();
    EXPECT_EQ(host.width, 256u);
    EXPECT_EQ(host.height, 240u);
    EXPECT_EQ(host.pitch, 1024u);
    // Samples follow emulated time: 60 pictures at 60.0988 Hz.
    EXPECT_TRUE(std::abs(static_cast<double>(host.samples) - 60 * 48000 / 60.0988) < 3);

    const auto size = core.fn<size_t (*)()>("retro_serialize_size")();
    ASSERT_TRUE(size > 4);
    std::vector<uint8_t> saved(size);
    ASSERT_TRUE(core.fn<bool (*)(void *, size_t)>("retro_serialize")(saved.data(), saved.size()));
    for (int i = 0; i < 30; ++i) run();
    const uint64_t expected = host.videoHash;
    ASSERT_TRUE(core.fn<bool (*)(const void *, size_t)>("retro_unserialize")(saved.data(), saved.size()));
    for (int i = 0; i < 30; ++i) run();
    EXPECT_EQ(host.videoHash, expected);
    std::vector<uint8_t> garbage(size, 0xff);
    EXPECT_TRUE(!core.fn<bool (*)(const void *, size_t)>("retro_unserialize")(garbage.data(), garbage.size()));

    const auto memorySize = core.fn<size_t (*)(unsigned)>("retro_get_memory_size");
    const auto memoryData = core.fn<void *(*)(unsigned)>("retro_get_memory_data");
    EXPECT_EQ(memorySize(RETRO_MEMORY_SYSTEM_RAM), 2048u);
    EXPECT_TRUE(memoryData(RETRO_MEMORY_SYSTEM_RAM) != nullptr);
    EXPECT_EQ(memorySize(RETRO_MEMORY_SAVE_RAM), 0u);
    unload();

    // The region option applies at load: a PAL 50 Hz machine.
    host.variables["matnes_region"] = "PAL 50 Hz";
    ASSERT_TRUE(load(&game));
    avInfo(&av);
    EXPECT_TRUE(std::abs(av.timing.fps - 50.007) < 0.001);
    EXPECT_EQ(core.fn<unsigned (*)()>("retro_get_region")(), static_cast<unsigned>(RETRO_REGION_PAL));
    unload();
    host.variables["matnes_region"] = "PAL locked to 60 Hz";
    ASSERT_TRUE(load(&game));
    avInfo(&av);
    EXPECT_TRUE(av.timing.fps == 60.0);
    EXPECT_TRUE(std::abs(av.timing.sample_rate - 48000.0 * 60.0 / 50.007) < 1.0);
    unload();
    core.fn<void (*)()>("retro_deinit")();
}

TEST_SUIT_END
