#include "bench.h"

#include "rom_file.h"

#include "board_profile.h"
#include "emulator_session.h"
#include "matnes_version.h"
#include "pixel_scaler.h"
#include "recording.h"
#include "savestate.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstring>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <thread>

#ifndef MATNES_BUILD_TYPE
#define MATNES_BUILD_TYPE "unknown"
#endif
#ifndef MATNES_LTO_ENABLED
#define MATNES_LTO_ENABLED 0
#endif
#ifndef MATNES_CXX_FLAGS
#define MATNES_CXX_FLAGS "unknown"
#endif

namespace matnes::bench {
namespace {
std::string readFile(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    return {std::istreambuf_iterator<char>(in), {}};
}

// First line of a file, or "" (e.g. /proc and /sys entries on Linux).
std::string firstLine(const std::string &path) {
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);
    return line;
}

std::string cpuModel() {
    std::ifstream in("/proc/cpuinfo");
    for (std::string line; std::getline(in, line);) {
        for (const char *key : {"model name", "Model", "Hardware"}) {
            if (line.rfind(key, 0) == 0) {
                const auto colon = line.find(':');
                if (colon != std::string::npos) return line.substr(line.find_first_not_of(" \t", colon + 1));
            }
        }
    }
    return "unknown";
}

std::string machineDescription() {
    std::string os = firstLine("/proc/sys/kernel/osrelease");
    const std::string model = firstLine("/proc/device-tree/model"); // Raspberry Pi boards.
    std::ostringstream out;
    out << (model.empty() ? cpuModel() : model.c_str()) << ", " << std::thread::hardware_concurrency()
        << " threads, Linux " << (os.empty() ? "?" : os);
    return out.str();
}

std::string cpuFrequency() {
    const std::string current = firstLine("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq");
    const std::string maximum = firstLine("/sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq");
    const std::string governor = firstLine("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
    if (current.empty()) return "unknown (no cpufreq)";
    return std::to_string(std::stol(current) / 1000) + " MHz of " +
           (maximum.empty() ? "?" : std::to_string(std::stol(maximum) / 1000)) + " MHz, governor " +
           (governor.empty() ? "?" : governor);
}

std::string temperature() {
    const std::string milli = firstLine("/sys/class/thermal/thermal_zone0/temp");
    if (milli.empty()) return "unknown";
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << std::stol(milli) / 1000.0 << " C";
    return out.str();
}

uint64_t number(const std::string &text) {
    uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value == 0) {
        throw std::invalid_argument("expected a positive number: " + text);
    }
    return value;
}
} // namespace

double percentile(const std::vector<double> &sorted, double fraction) {
    if (sorted.empty()) return 0.0;
    const auto rank = static_cast<std::size_t>(std::ceil(fraction * static_cast<double>(sorted.size())));
    return sorted[std::min(sorted.size(), std::max<std::size_t>(rank, 1)) - 1];
}

int runCommand(const std::vector<std::string> &args, std::ostream &out, std::ostream &err) {
    std::optional<std::string> rom, input, report;
    uint64_t frames = 3600, warmup = 300;
    for (std::size_t i = 0; i < args.size(); i += 2) {
        if (i + 1 >= args.size()) throw std::invalid_argument("missing value for " + args[i]);
        const std::string &option = args[i], &value = args[i + 1];
        if (option == "--rom" && !rom) rom = value;
        else if (option == "--input" && !input) input = value;
        else if (option == "--out" && !report) report = value;
        else if (option == "--frames") frames = number(value);
        else if (option == "--warmup") warmup = number(value);
        else throw std::invalid_argument("unknown or repeated option: " + option);
    }
    if (!rom || !input) throw std::invalid_argument("bench needs --rom and --input REPLAY.mnr");

    const std::string romBytes = romfile::read(*rom); // .nes, .zip or ARCHIVE.zip/ENTRY.nes.
    std::istringstream recordingText(readFile(*input));
    const Recording recording = parseRecording(recordingText);
    EmulatorSession session;
    session.setAudioRate(48000); // The audio mix runs, as in the frontends.
    const RegionMode mode = recording.region == Region::Pal ? RegionMode::Pal50 : RegionMode::Hz60;
    if (!session.load({reinterpret_cast<const uint8_t *>(romBytes.data()), romBytes.size()}, mode) ||
        !session.play(recording)) {
        throw std::runtime_error(session.error());
    }
    // Past its end the recording would release the pads; keep its last
    // input instead so action continues for the whole measurement.
    const auto lastPads = recording.padsAt(recording.frames == 0 ? 0 : recording.frames - 1);

    std::vector<float> drain(8192);
    std::vector<double> times;
    times.reserve(static_cast<std::size_t>(frames));
    using Clock = std::chrono::steady_clock;
    for (uint64_t picture = 0; picture < warmup + frames; ++picture) {
        if (!session.playing()) {
            session.setButtons(0, lastPads[0]);
            session.setButtons(1, lastPads[1]);
        }
        const auto start = Clock::now();
        if (!session.stepPicture()) throw std::runtime_error("emulation stopped: " + session.error());
        while (session.audioAvailable() > 0) {
            session.readAudio({drain.data(), std::min(drain.size(), session.audioAvailable())});
        }
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (picture >= warmup) times.push_back(ms);
    }
    const uint64_t hash = machineHash(*session.machine());
    std::vector<double> sorted = times;
    std::sort(sorted.begin(), sorted.end());
    double sum = 0;
    for (double t : times) sum += t;
    const double budget = recording.region == Region::Pal ? 20.0 : 1000.0 / 60.0988;
    std::size_t over = 0, longestRun = 0, run = 0;
    for (double t : times) {
        run = t > budget ? run + 1 : 0;
        over += t > budget ? 1 : 0;
        longestRun = std::max(longestRun, run);
    }

    std::ostringstream text;
    text << std::fixed << std::setprecision(3);
    text << "matnes " << version << " bench\n"
         << "rom-crc " << std::hex << std::uppercase << std::setw(8) << std::setfill('0')
         << prgChrCrc32([&] {
                std::istringstream bytes(romBytes, std::ios::binary);
                return cartrige::loadRom(bytes);
            }()) << std::dec << std::setfill(' ') << "\n"
         << "region " << regionName(recording.region) << " (replay " << recording.frames << " frames)\n"
         << "machine " << machineDescription() << "\n"
         << "cpu-frequency " << cpuFrequency() << "\n"
         << "temperature-after " << temperature() << "\n"
         << "compiler " <<
#if defined(__clang__)
            "clang "
#elif defined(__GNUC__)
            "gcc "
#endif
         << __VERSION__ << ", build " << MATNES_BUILD_TYPE << ", flags " << MATNES_CXX_FLAGS
         << (MATNES_LTO_ENABLED ? ", lto on" : ", lto off") << "\n"
         << "pictures warmup " << warmup << " measured " << frames << "\n"
         << "ms-per-picture mean " << sum / static_cast<double>(times.size()) << " p50 " << percentile(sorted, 0.5)
         << " p95 " << percentile(sorted, 0.95) << " p99 " << percentile(sorted, 0.99) << " max " << sorted.back()
         << "\n"
         << "budget " << budget << " ms: over " << over << " (" << 100.0 * static_cast<double>(over) / static_cast<double>(times.size())
         << " %), longest run " << longestRun << "\n"
         << "emulated-pictures-per-second " << 1000.0 * static_cast<double>(times.size()) / sum << "\n"
         << "final-hash " << std::hex << std::uppercase << std::setw(16) << std::setfill('0') << hash << std::dec << "\n";
    // Pixel smoothing (presentation, once per new picture): CPU cost of the
    // 2x scalers on the last picture, mean of 100 runs.
    if (const ScreenFrames *frames = session.frames()) {
        std::vector<uint32_t> source(static_cast<std::size_t>(ScreenFrames::width * ScreenFrames::height));
        std::memcpy(source.data(), frames->completed().data(), source.size() * sizeof(uint32_t));
        std::vector<uint32_t> scaled(4 * source.size());
        text << "pixels-ms-per-picture";
        for (const auto mode : {PixelMode::Rounded, PixelMode::Smooth}) {
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < 100; ++i) scale2x(mode, source, ScreenFrames::width, ScreenFrames::height, scaled);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 100.0;
            text << ' ' << pixelModeName(mode) << ' ' << ms;
        }
        text << "\n";
    }
    out << text.str();
    if (report) {
        std::ofstream file(*report, std::ios::trunc);
        file << text.str();
        if (!file) throw std::runtime_error("cannot write " + *report);
        err << "report written to " << *report << '\n';
    }
    return 0;
}
} // namespace matnes::bench
