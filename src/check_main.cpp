#include "bench.h"
#include "checkpoints.h"
#include "diagnostics.h"
#include "matnes_version.h"
#include "state_tools.h"
#include "graphics_tools.h"
#include "nes_ppu.h"
#include "apu2a03.h"
#include "board_profile.h"
#include "debug_tools.h"
#include "savestate.h"
#include "recording.h"
#include "save_ram.h"
#include "audio_output.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {
uint64_t positiveNumber(std::string_view text) {
    uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value == 0) {
        throw std::invalid_argument("expected a positive decimal integer");
    }
    return value;
}

void printTrace(const matnes::cpu::Cpu::InstructionTrace &trace) {
    if (!trace.opcode) {
        throw std::runtime_error("opcode is unavailable through side-effect-free peek");
    }
    std::cout << std::dec << "CYC:" << trace.cycle << std::hex << std::uppercase
              << std::setfill('0') << " PC:$" << std::setw(4) << trace.pc
              << ":" << std::setw(2) << static_cast<unsigned>(*trace.opcode)
              << " A:" << std::setw(2) << static_cast<unsigned>(trace.a)
              << " X:" << std::setw(2) << static_cast<unsigned>(trace.x)
              << " Y:" << std::setw(2) << static_cast<unsigned>(trace.y)
              << " P:" << std::setw(2) << static_cast<unsigned>(trace.p)
              << " SP:" << std::setw(2) << static_cast<unsigned>(trace.sp) << '\n';
}
int report(const matnes::diagnostics::Result &result) {
    using matnes::diagnostics::Outcome;
    auto &out = result.outcome == Outcome::Pass ? std::cout : std::cerr;
    out << (result.outcome == Outcome::Pass ? "PASS: " :
            (result.outcome == Outcome::Timeout ? "TIMEOUT: " : "FAIL: "))
        << result.message << "\ncycles=" << result.cycles;
    if (result.instructions != 0) out << " instructions=" << result.instructions;
    out << " resets=" << result.resets << '\n';
    if (!result.text.empty()) out << result.text << '\n';
    if (result.outcome != Outcome::Pass) {
        out << "Recent instructions (up to 16):\n";
        for (const auto &line : result.history) out << line << '\n';
    }
    return result.outcome == Outcome::Pass ? 0 : 1;
}
// Save the last published picture as binary PPM (P6, 256x240).
void writePpm(const matnes::NesPpu &ppu, const std::string &path) {
    const std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("cannot write " + temporary);
        out << "P6\n" << matnes::ScreenFrames::width << ' ' << matnes::ScreenFrames::height << "\n255\n";
        for (const auto &pixel : ppu.frames().completed()) {
            out.write(reinterpret_cast<const char *>(pixel.data()), 3);
        }
        if (!out.flush()) throw std::runtime_error("cannot write " + temporary);
    }
    std::filesystem::rename(temporary, path);
}

struct RunRequest {
    uint64_t frames = 0;
    std::string_view ppmPath;
    std::string_view symbolPath;
    std::string_view breakAt;
    std::string_view watch;
    bool dumpRam = false;
    bool dumpPpu = false;
};

// DBG1: headless run that stops after N pictures, at a breakpoint or at a
// watched access, then prints registers, recent instructions and dumps.
int runDebugCommand(matnes::Machine &machine, const RunRequest &request, matnes::DebugPort *port) {
    matnes::SymbolTable symbols;
    if (!request.symbolPath.empty()) {
        std::ifstream file{std::string(request.symbolPath)};
        if (!file) throw std::runtime_error("cannot open symbol file " + std::string(request.symbolPath));
        symbols = matnes::SymbolTable::parse(file);
    }
    matnes::DebugRunOptions options;
    options.frames = request.frames;
    options.extraObserver = port;
    if (!request.breakAt.empty()) {
        options.breakAt = matnes::parseAddress(request.breakAt, symbols);
        if (!options.breakAt) throw std::invalid_argument("unknown --break address or symbol: " + std::string(request.breakAt));
    }
    if (!request.watch.empty()) {
        options.watch = matnes::parseWatchpoint(request.watch, symbols);
        if (!options.watch) throw std::invalid_argument("bad --watch, expected ADR[:r|w|rw]: " + std::string(request.watch));
    }
    const auto result = matnes::runDebug(machine, options);
    if (port) port->flush();
    std::cout << matnes::formatDebugReport(machine, result, symbols);
    if (request.dumpRam) std::cout << "RAM $0000-$07FF:\n" << matnes::hexDump(machine, 0x0000, 0x800);
    const auto *ppu = dynamic_cast<const matnes::NesPpu *>(&machine.ppuClock());
    if (request.dumpPpu) {
        if (!ppu) {
            std::cout << "PPU: not available\n";
        } else {
            std::cout << "PPU registers (peek $2000-$2007):";
            for (uint8_t index = 0; index < 8; ++index) {
                const auto value = ppu->peekRegister(index);
                std::cout << ' ' << (value ? matnes::hexDump(&*value, 1, 0).substr(6, 2) : std::string("--"));
            }
            std::cout << "\nPalette RAM:\n" << matnes::hexDump(ppu->paletteRam().data(), 32, 0x3f00)
                      << "OAM:\n" << matnes::hexDump(ppu->oam().data(), 256, 0)
                      << "CIRAM (nametable pages 0 and 1):\n" << matnes::hexDump(ppu->ciram().data(), 2048, 0x2000);
        }
    }
    if (!request.ppmPath.empty()) {
        if (!ppu) throw std::logic_error("--ppm requires the NES PPU");
        writePpm(*ppu, std::string(request.ppmPath));
    }
    return result.stop == matnes::DebugRunResult::Stop::Timeout ? 1 : 0;
}

// --hold F1-F2:a,start: buttons held while pictures F1..F2 (1-based) are emulated.
struct Hold {
    uint64_t first = 0;
    uint64_t last = 0;
    unsigned port = 0;
    uint8_t mask = 0;
};
Hold parseHold(std::string_view text, unsigned port) {
    const auto colon = text.find(':');
    const auto dash = text.find('-');
    if (colon == std::string_view::npos || dash == std::string_view::npos || dash > colon) {
        throw std::invalid_argument("--hold expects F1-F2:BUTTONS");
    }
    Hold hold{positiveNumber(text.substr(0, dash)), positiveNumber(text.substr(dash + 1, colon - dash - 1)), port, 0};
    if (hold.last < hold.first) throw std::invalid_argument("--hold frame range is reversed");
    std::string_view names = text.substr(colon + 1);
    while (!names.empty()) {
        const auto comma = names.find(',');
        const std::string_view name = names.substr(0, comma);
        static constexpr std::pair<std::string_view, uint8_t> table[] = {
            {"a", matnes::button::a}, {"b", matnes::button::b}, {"select", matnes::button::select},
            {"start", matnes::button::start}, {"up", matnes::button::up}, {"down", matnes::button::down},
            {"left", matnes::button::left}, {"right", matnes::button::right}};
        bool known = false;
        for (const auto &[label, bit] : table) {
            if (label == name) {
                hold.mask = static_cast<uint8_t>(hold.mask | bit);
                known = true;
            }
        }
        if (!known) throw std::invalid_argument("unknown button: " + std::string(name));
        names = comma == std::string_view::npos ? std::string_view{} : names.substr(comma + 1);
    }
    if (hold.mask == 0) throw std::invalid_argument("--hold needs at least one button");
    return hold;
}

// ST1 check: run N pictures, save, run M -> hash; load, run M again -> same
// hash and identical machine state. Prints the state size and both hashes.
int verifyState(matnes::Machine &machine, uint64_t frames, uint64_t more) {
    constexpr uint64_t budgetPerFrame = 2 * 33248;
    const auto run = [&](uint64_t count) {
        for (uint64_t i = 0; i < count; ++i) {
            if (!machine.runUntilFrame(budgetPerFrame)) throw std::runtime_error("no picture published");
        }
    };
    run(frames);
    const auto state = matnes::saveMachineState(machine);
    run(more);
    const auto expected = matnes::machineHash(machine);
    const auto expectedState = matnes::saveMachineState(machine);
    matnes::loadMachineState(machine, state);
    run(more);
    const auto replay = matnes::machineHash(machine);
    const bool same = replay == expected && matnes::saveMachineState(machine) == expectedState;
    std::cout << "state-verify frames=" << frames << " more=" << more << " bytes=" << state.size() << std::hex
              << std::uppercase << " hash=" << expected << " replay=" << replay << std::dec
              << (same ? " OK" : " MISMATCH") << '\n';
    return same ? 0 : 1;
}

// Run N published pictures and save the last one as binary PPM (P6, 256x240).
// Budget: two NTSC/PAL frames of CPU cycles per requested picture.
struct RecordingOptions {
    std::string_view recordPath;
    std::string_view playPath;
    uint64_t recordStart = 0;
    std::optional<matnes::Recording> play;
    std::string_view wavPath; // Optional mono 16-bit 48 kHz WAV of the APU output.
    std::string_view wavMix = "all"; // all, apu (expansion muted) or 5b (expansion solo).
    float expansionLevel = matnes::audio::defaultExpansionLevel;
    std::string_view savPath; // Battery RAM file: loaded before, written after if changed.
};

constexpr unsigned wavRate = 48000;

// Collects the mixed APU output through the same PcmGenerator as the frontends.
struct WavTap final : matnes::ICycleListener {
    const matnes::Apu2A03 *apu = nullptr;
    matnes::audio::PcmGenerator *pcm = nullptr;
    const matnes::Cartridge *expansion = nullptr; // Set only for boards with expansion audio.
    bool apuOn = true;
    float expansionLevel = matnes::audio::defaultExpansionLevel;
    matnes::audio::ApuMixer mixer;
    void onCpuCycle() override {
        pcm->onCpuCycle((apuOn ? mixer(*apu) : 0.0f) + (expansion ? expansionLevel * expansion->expansionAudio() : 0.0f));
    }
};

void writeWav(const std::vector<int16_t> &samples, const std::string &path) {
    const auto u32 = [](std::ofstream &out, uint32_t v) {
        for (int i = 0; i < 4; ++i) out.put(static_cast<char>((v >> (8 * i)) & 0xFF));
    };
    const auto u16 = [](std::ofstream &out, uint16_t v) {
        out.put(static_cast<char>(v & 0xFF));
        out.put(static_cast<char>(v >> 8));
    };
    const std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        const auto bytes = static_cast<uint32_t>(samples.size() * 2);
        out.write("RIFF", 4);
        u32(out, 36 + bytes);
        out.write("WAVEfmt ", 8);
        u32(out, 16);
        u16(out, 1); // PCM
        u16(out, 1); // Mono
        u32(out, wavRate);
        u32(out, wavRate * 2);
        u16(out, 2);
        u16(out, 16);
        out.write("data", 4);
        u32(out, bytes);
        for (int16_t sample : samples) u16(out, static_cast<uint16_t>(sample));
        if (!out.flush()) throw std::runtime_error("cannot write " + temporary);
    }
    std::filesystem::rename(temporary, path);
}

void writeRecording(const matnes::Recording &recording, const std::string &path) {
    const std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << matnes::formatRecording(recording);
        if (!out.flush()) throw std::runtime_error("cannot write " + temporary);
    }
    std::filesystem::rename(temporary, path);
}

int runFrames(matnes::Machine &machine, uint64_t frames, const std::string &path, const std::vector<Hold> &holds,
              const RecordingOptions &recording) {
    const auto *ppu = dynamic_cast<const matnes::NesPpu *>(&machine.ppuClock());
    if (!ppu) throw std::logic_error("frames requires the NES PPU");
    constexpr uint64_t budgetPerFrame = 2 * 33248;
    const uint64_t start = machine.clocks().cpuCycles;
    matnes::Recording out;
    matnes::InputRecorder recorder;
    const bool recordInput = !recording.recordPath.empty();
    if (recordInput) {
        out.romCrc = matnes::prgChrCrc32(machine.cartridge().rom());
        out.region = machine.timing().region;
    }
    if (!recording.savPath.empty()) {
        if (!machine.cartridge().hasBatteryRam()) throw std::invalid_argument("--sav: this board has no battery-backed RAM");
        if (const auto bytes = matnes::readSaveRam(std::string(recording.savPath))) {
            if (!machine.mutableCartridge().loadBatteryRam(*bytes)) {
                throw std::runtime_error("--sav: the file has " + std::to_string(bytes->size()) + " bytes, the board " +
                                         std::to_string(machine.cartridge().batteryRam().size()));
            }
        }
    }
    std::unique_ptr<matnes::audio::PcmGenerator> pcm;
    WavTap wavTap;
    std::vector<int16_t> wav;
    std::vector<float> chunk;
    if (!recording.wavPath.empty()) {
        const auto *apu = dynamic_cast<const matnes::Apu2A03 *>(&machine.apuClock());
        if (!apu) throw std::logic_error("--wav requires the 2A03 APU");
        const matnes::TimingProfile &t = machine.timing();
        const double cpuHz = static_cast<double>(t.masterHzNumerator) /
                             (static_cast<double>(t.masterHzDenominator) * t.cpuDivider);
        pcm = std::make_unique<matnes::audio::PcmGenerator>(cpuHz, wavRate);
        wavTap.apu = apu;
        wavTap.pcm = pcm.get();
        if (machine.cartridge().hasExpansionAudio() && recording.wavMix != "apu") wavTap.expansion = &machine.cartridge();
        wavTap.apuOn = recording.wavMix != "5b";
        wavTap.expansionLevel = recording.expansionLevel;
        machine.setCycleListener(&wavTap);
    }
    for (uint64_t frame = 0; frame < frames; ++frame) {
        std::array<uint8_t, 2> held{};
        if (recording.play) {
            held = recording.play->padsAt(frame);
        } else {
            for (const Hold &hold : holds) {
                if (frame + 1 >= hold.first && frame + 1 <= hold.last) held[hold.port] |= hold.mask;
            }
        }
        if (recordInput && frame >= recording.recordStart) {
            if (frame == recording.recordStart && frame != 0) out.startState = matnes::saveMachineState(machine);
            recorder.frame(frame - recording.recordStart, held);
        }
        machine.setButtons(0, held[0]);
        machine.setButtons(1, held[1]);
        if (!machine.runUntilFrame(budgetPerFrame)) {
            machine.setCycleListener(nullptr);
            std::cerr << "TIMEOUT: no picture published within " << budgetPerFrame << " CPU cycles\n";
            return 1;
        }
        if (pcm) {
            chunk.resize(pcm->ring().size());
            const std::size_t real = pcm->ring().pop(chunk);
            for (std::size_t i = 0; i < real; ++i) {
                wav.push_back(static_cast<int16_t>(std::lround(std::clamp(chunk[i], -1.0f, 1.0f) * 32767.0f)));
            }
        }
    }
    machine.setCycleListener(nullptr);
    writePpm(*ppu, path);
    const bool savWritten = !recording.savPath.empty() && machine.cartridge().batteryRamDirty();
    if (savWritten) {
        matnes::writeSaveRam(std::string(recording.savPath), machine.cartridge().batteryRam());
        machine.mutableCartridge().markBatteryRamSaved();
    }
    if (pcm) writeWav(wav, std::string(recording.wavPath));
    if (recordInput) {
        out.frames = frames - recording.recordStart;
        out.changes = recorder.changes();
        writeRecording(out, std::string(recording.recordPath));
    }
    std::cerr << "frames=" << ppu->frameNumber() << " cycles=" << (machine.clocks().cpuCycles - start)
              << " pc=$" << std::hex << std::uppercase << machine.cpu().PC() << std::dec << " ppm=" << path;
    if (recordInput) std::cerr << " recorded=" << recording.recordPath << " changes=" << out.changes.size();
    if (pcm) std::cerr << " wav=" << recording.wavPath << " samples=" << wav.size();
    if (savWritten) std::cerr << " sav=" << recording.savPath;
    std::cerr << '\n';
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::cout << "matnes-check " << matnes::version << " (" << matnes::buildType << ")\n";
        return 0;
    }
    try {
        if (argc >= 2 && std::string_view(argv[1]) == "bench") {
            return matnes::bench::runCommand(std::vector<std::string>(argv + 2, argv + argc), std::cout, std::cerr);
        }
        if (argc >= 2 && std::string_view(argv[1]) == "replay") {
            return matnes::checkpoints::runCommand(std::vector<std::string>(argv + 2, argv + argc), std::cout, std::cerr);
        }
        if (argc >= 2 && std::string_view(argv[1]) == "sprites") {
            return matnes::graphics::runSpritesCommand(std::vector<std::string>(argv + 2, argv + argc), std::cout, std::cerr);
        }
        if (argc >= 2 && std::string_view(argv[1]) == "map") {
            return matnes::graphics::runMapCommand(std::vector<std::string>(argv + 2, argv + argc), std::cout, std::cerr);
        }
        if (argc >= 2 && std::string_view(argv[1]) == "state") {
            return matnes::statetools::run(std::vector<std::string>(argv + 2, argv + argc), std::cout, std::cerr);
        }
        if (argc < 2 || (std::string_view(argv[1]) != "trace" && std::string_view(argv[1]) != "blargg" &&
                         std::string_view(argv[1]) != "frames" && std::string_view(argv[1]) != "run" &&
                         std::string_view(argv[1]) != "state-verify")) {
            throw std::invalid_argument("usage: matnes-check trace|blargg --rom PATH --max-cycles N "
                                        "[--instructions N | --reference PATH --test-mode nestest] "
                                        "[--region ntsc|pal] [--sprite-limit on|off] [--board TYPE [--prg-ram-kib N]] (TYPE: see docs/mappers.md)\n"
                                        "       matnes-check frames --rom PATH --frames N --ppm OUT.ppm "
                                        "[--board ...]\n"
                                        "       matnes-check run --rom PATH --frames N [--symbols S] "
                                        "[--break PC|label] [--watch ADR[:r|w]] [--dump-ram] [--dump-ppu] "
                                        "[--ppm OUT.ppm] [--board ...]\n"
                                        "       frames: [--hold F1-F2:BUTTONS | --play IN.mnr] [--record OUT.mnr [--record-start F]] "
                                        "[--wav OUT.wav [--wav-mix all|apu|5b] [--exp-level 0-2]] [--sav FILE.sav]\n"
                                        "       matnes-check sprites --rom PATH --play IN.mnr --out DIR [--frames N] [--sprite-limit on|off]\n"
                                        "       matnes-check map --rom PATH --play IN.mnr --out FILE.png [--frames N] [--keep first|last] [--min-pictures N]\n"
                                        "       matnes-check state-verify --rom PATH --frames N --more M [--board ...]\n"
                                        "       any command: [--debug-port] prints CPU writes to $401B on stderr");
        }
        const std::string_view command(argv[1]);
        std::string_view romPath;
        std::string_view referencePath;
        std::string_view testMode;
        uint64_t maxCycles = 0;
        uint64_t instructions = 3;
        bool haveInstructions = false;
        std::optional<matnes::BoardType> board;
        std::optional<matnes::Region> region;
        std::optional<uint64_t> prgRamKiB;
        std::optional<bool> spriteLimit;
        uint64_t frames = 0;
        std::string_view ppmPath;
        std::vector<Hold> holds;
        RunRequest run;
        RecordingOptions recording;
        bool haveRecordStart = false;
        uint64_t more = 0;
        bool debugPort = false;
        for (int i = 2; i < argc; i += 2) {
            const std::string_view option(argv[i]);
            // Value-less flags take one argument slot.
            if (option == "--debug-port" && !debugPort) { debugPort = true; --i; continue; }
            if (option == "--dump-ram" && !run.dumpRam) { run.dumpRam = true; --i; continue; }
            if (option == "--dump-ppu" && !run.dumpPpu) { run.dumpPpu = true; --i; continue; }
            if (i + 1 == argc) {
                throw std::invalid_argument("missing option value");
            }
            const std::string_view value(argv[i + 1]);
            if (option == "--hold" || option == "--hold2") {
                holds.push_back(parseHold(value, option == "--hold2" ? 1u : 0u));
            } else if (option == "--symbols" && run.symbolPath.empty()) {
                run.symbolPath = value;
            } else if (option == "--break" && run.breakAt.empty()) {
                run.breakAt = value;
            } else if (option == "--watch" && run.watch.empty()) {
                run.watch = value;
            } else if (option == "--rom" && romPath.empty()) {
                romPath = value;
            } else if (option == "--max-cycles" && maxCycles == 0) {
                maxCycles = positiveNumber(value);
            } else if (option == "--reference" && referencePath.empty()) {
                referencePath = value;
            } else if (option == "--test-mode" && testMode.empty()) {
                testMode = value;
            } else if (option == "--instructions" && !haveInstructions) {
                instructions = positiveNumber(value);
                haveInstructions = true;
            } else if (option == "--more" && more == 0) {
                more = positiveNumber(value);
            } else if (option == "--frames" && frames == 0) {
                frames = positiveNumber(value);
            } else if (option == "--record" && recording.recordPath.empty()) {
                recording.recordPath = value;
            } else if (option == "--wav" && recording.wavPath.empty()) {
                recording.wavPath = value;
            } else if (option == "--wav-mix") {
                if (value != "all" && value != "apu" && value != "5b") throw std::invalid_argument("--wav-mix must be all, apu or 5b");
                recording.wavMix = value;
            } else if (option == "--sav") {
                recording.savPath = value;
            } else if (option == "--exp-level") {
                const float level = std::stof(std::string(value));
                if (!(level >= 0.0f && level <= matnes::audio::maxExpansionLevel))
                    throw std::invalid_argument("--exp-level must be 0 to 2");
                recording.expansionLevel = level;
            } else if (option == "--play" && recording.playPath.empty()) {
                recording.playPath = value;
            } else if (option == "--record-start" && !haveRecordStart) {
                const auto result = std::from_chars(value.data(), value.data() + value.size(), recording.recordStart);
                if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
                    throw std::invalid_argument("--record-start expects a picture number");
                }
                haveRecordStart = true;
            } else if (option == "--ppm" && ppmPath.empty()) {
                ppmPath = value;
            } else if (option == "--board" && !board) {
                board = matnes::parseBoardType(value);
                if (!board) throw std::invalid_argument("--board must be nrom, fme7, 5b, mmc1, uxrom, cnrom, axrom, mmc3, mmc2, mmc4, colordreams, bnrom, gxrom, camerica, vrc or mmc5");
            } else if (option == "--sprite-limit" && !spriteLimit) {
                if (value != "on" && value != "off") throw std::invalid_argument("--sprite-limit must be on or off");
                spriteLimit = value == "on";
            } else if (option == "--region" && !region) {
                region = matnes::parseRegion(value);
                if (!region) throw std::invalid_argument("--region must be ntsc or pal");
            } else if (option == "--prg-ram-kib" && !prgRamKiB) {
                uint64_t kib = 0;
                const auto result = std::from_chars(value.data(), value.data() + value.size(), kib);
                if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || kib > 512) {
                    throw std::invalid_argument("--prg-ram-kib must be a decimal KiB count up to 512");
                }
                prgRamKiB = kib;
            } else {
                throw std::invalid_argument("unknown or repeated option: " + std::string(option));
            }
        }
        const bool runOnly = !run.symbolPath.empty() || !run.breakAt.empty() || !run.watch.empty() || run.dumpRam || run.dumpPpu;
        if (runOnly && command != "run") {
            throw std::invalid_argument("--symbols, --break, --watch, --dump-ram and --dump-ppu belong to the run command");
        }
        if ((more != 0) != (command == "state-verify")) {
            throw std::invalid_argument("state-verify takes --rom, --frames N and --more M");
        }
        if (!recording.wavPath.empty() && command != "frames") {
            throw std::invalid_argument("--wav is a frames option");
        }
        if (!recording.savPath.empty() && command != "frames") {
            throw std::invalid_argument("--sav is a frames option");
        }
        if (command == "state-verify") {
            if (romPath.empty() || frames == 0 || maxCycles != 0 || haveInstructions || !referencePath.empty() ||
                !testMode.empty() || !ppmPath.empty() || !holds.empty()) {
                throw std::invalid_argument("state-verify takes --rom, --frames N and --more M (plus board options)");
            }
        } else if (command == "run") {
            if (romPath.empty() || frames == 0 || maxCycles != 0 || haveInstructions || !referencePath.empty() ||
                !testMode.empty()) {
                throw std::invalid_argument("run takes --rom and --frames (plus debug and board options)");
            }
            run.frames = frames;
            run.ppmPath = ppmPath;
        } else if (command == "frames") {
            const bool playing = !recording.playPath.empty();
            if (romPath.empty() || (frames == 0 && !playing) || ppmPath.empty() || maxCycles != 0 ||
                haveInstructions || !referencePath.empty() || !testMode.empty()) {
                throw std::invalid_argument("frames takes --rom, --frames and --ppm (plus board options)");
            }
            if (playing && !holds.empty()) throw std::invalid_argument("--play and --hold cannot be combined");
            if (haveRecordStart && recording.recordPath.empty()) throw std::invalid_argument("--record-start needs --record");
            if (playing) {
                std::ifstream file{std::string(recording.playPath)};
                if (!file) throw std::runtime_error("cannot open recording " + std::string(recording.playPath));
                recording.play = matnes::parseRecording(file);
                if (frames == 0) frames = recording.play->frames;
            }
            if (recording.recordStart >= frames && !recording.recordPath.empty()) {
                throw std::invalid_argument("--record-start must lie before the last picture");
            }
        } else if (!recording.recordPath.empty() || !recording.playPath.empty() || haveRecordStart ||
                   !recording.wavPath.empty()) {
            throw std::invalid_argument("--record, --record-start and --play belong to the frames command");
        } else if (romPath.empty() || maxCycles == 0) {
            throw std::invalid_argument("--rom and --max-cycles are required");
        } else if (frames != 0 || !ppmPath.empty() || !holds.empty()) {
            throw std::invalid_argument("--frames, --ppm and --hold belong to the frames command");
        }
        if (command == "blargg" && (haveInstructions || !referencePath.empty() || !testMode.empty())) {
            throw std::invalid_argument("blargg does not accept trace/reference/test-mode options");
        }
        if ((!referencePath.empty() && (testMode != "nestest" || haveInstructions)) ||
            (referencePath.empty() && !testMode.empty())) {
            throw std::invalid_argument("reference comparison requires --test-mode nestest and no --instructions");
        }
        if (prgRamKiB && !board) {
            throw std::invalid_argument("--prg-ram-kib refines an explicit --board profile");
        }
        if (testMode == "nestest" && region && *region != matnes::Region::Ntsc) {
            throw std::invalid_argument("the nestest reference log is NTSC");
        }
        auto rom = matnes::cartrige::loadRom(std::string(romPath));
        std::unique_ptr<matnes::Cartridge> cartridge;
        if (board) {
            matnes::ExplicitProfile chosen{*board, region, std::nullopt, std::nullopt};
            if (prgRamKiB) chosen.prgRamSize = static_cast<std::size_t>(*prgRamKiB) * 1024;
            cartridge = std::make_unique<matnes::Cartridge>(std::move(rom), chosen);
        } else {
            cartridge = std::make_unique<matnes::Cartridge>(std::move(rom));
        }
        std::cerr << "Loaded " << matnes::describeBoard(*cartridge->profile(), cartridge->rom()) << '\n';
        // --region alone overrides only the machine clock of a detected profile
        // (e.g. a European dump in 60 Hz NTSC mode); the board stays as detected.
        const auto machineRegion = region.value_or(cartridge->profile()->region);
        if (machineRegion != cartridge->profile()->region) {
            std::cerr << "Machine region override: " << matnes::regionName(machineRegion) << '\n';
        }
        auto ppu = std::make_unique<matnes::NesPpu>();
        // Drawing option only (see NesPpu::setSpriteLimit): timing and flags stay as on hardware.
        if (spriteLimit) ppu->setSpriteLimit(*spriteLimit);
        matnes::Machine machine(std::move(cartridge), std::move(ppu),
                                std::make_unique<matnes::Apu2A03>(machineRegion), nullptr, machineRegion);
        matnes::DebugPort port(&std::cerr);
        if (command == "run") return runDebugCommand(machine, run, debugPort ? &port : nullptr);
        if (debugPort) machine.observeBus(&port);
        if (command == "blargg") return report(matnes::diagnostics::runBlargg(machine, maxCycles));
        if (command == "frames") {
            if (recording.play) matnes::prepareMachineForRecording(machine, *recording.play);
            return runFrames(machine, frames, std::string(ppmPath), holds, recording);
        }
        if (command == "state-verify") return verifyState(machine, frames, more);
        if (!referencePath.empty()) {
            std::ifstream reference{std::string(referencePath)};
            if (!reference) throw std::runtime_error("cannot open reference file");
            return report(matnes::diagnostics::compareNestest(machine, reference, maxCycles));
        }
        uint64_t completed = 0;
        // The budget counts program cycles after the synchronous cold reset;
        // trace timestamps remain absolute and include its seven bus cycles.
        const uint64_t firstCycle = machine.cpu().cycles();
        while (machine.cpu().cycles() - firstCycle < maxCycles) {
            if (const auto trace = machine.instructionTrace()) {
                printTrace(*trace);
            }
            machine.tick();
            if (machine.cpu().atInstructionBoundary() && ++completed == instructions) {
                std::cerr << "Completed " << std::dec << completed << " instructions in "
                          << (machine.cpu().cycles() - firstCycle) << " cycles; $0010=$" << std::hex
                          << std::uppercase << std::setfill('0') << std::setw(2)
                          << static_cast<unsigned>(*machine.cpu().peek(0x10)) << '\n';
                return 0;
            }
        }
        std::cerr << "Cycle limit reached before requested instructions completed\n";
        return 1;
    } catch (const std::exception &error) {
        std::cerr << "matnes-check: " << error.what() << '\n';
        return 1;
    }
}
