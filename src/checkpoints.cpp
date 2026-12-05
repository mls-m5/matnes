#include "checkpoints.h"

#include "nes_ppu.h"

#include <fstream>
#include <iomanip>
#include <iterator>
#include <optional>
#include <ostream>
#include <istream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace matnes::checkpoints {
namespace {
std::string hex(uint64_t value, int digits) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setw(digits) << std::setfill('0') << value;
    return out.str();
}

struct Fnv {
    uint64_t hash = 0xcbf29ce484222325ull;
    void add(uint8_t byte) {
        hash ^= byte;
        hash *= 0x100000001b3ull;
    }
};

std::vector<std::string> lines(const std::string &text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back(); // A golden file checked out with CRLF (Windows).
        out.push_back(line);
    }
    return out;
}

// "frame name key=value key=value ..." -> ordered fields (frame and name first).
std::vector<std::pair<std::string, std::string>> fields(const std::string &line) {
    std::vector<std::pair<std::string, std::string>> out;
    std::istringstream in(line);
    std::string frame, name;
    in >> frame >> name;
    out.emplace_back("frame", frame);
    out.emplace_back("name", name);
    for (std::string token; in >> token;) {
        const auto eq = token.find('=');
        out.emplace_back(token.substr(0, eq), eq == std::string::npos ? "" : token.substr(eq + 1));
    }
    return out;
}
} // namespace

std::vector<Checkpoint> parseCheckpoints(std::istream &input) {
    std::vector<Checkpoint> out;
    std::string line;
    for (unsigned number = 1; std::getline(input, line); ++number) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        std::istringstream in(line);
        Checkpoint checkpoint;
        if (!(in >> checkpoint.frame)) {
            if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
            throw std::invalid_argument("checkpoints line " + std::to_string(number) + ": expected 'frame name'");
        }
        if (!(in >> checkpoint.name)) checkpoint.name = "frame" + std::to_string(checkpoint.frame);
        if (!out.empty() && checkpoint.frame <= out.back().frame) {
            throw std::invalid_argument("checkpoints line " + std::to_string(number) + ": frames must increase");
        }
        out.push_back(checkpoint);
    }
    return out;
}

std::string coreStatus(const Machine &machine) {
    const auto &cpu = machine.cpu();
    std::ostringstream out;
    out << "pc=" << hex(cpu.PC(), 4) << " a=" << hex(cpu.A(), 2) << " x=" << hex(cpu.X(), 2) << " y=" << hex(cpu.Y(), 2)
        << " p=" << hex(cpu.status(), 2) << " sp=" << hex(cpu.stack(), 2) << " cyc=" << machine.clocks().cpuCycles;
    Fnv ram, prg, picture;
    for (uint16_t address = 0; address < 0x800; ++address) ram.add(machine.peek(address).value_or(0));
    for (unsigned address = 0x6000; address < 0x8000; ++address) {
        const auto value = machine.peek(static_cast<uint16_t>(address));
        prg.add(value ? *value : 0);
        prg.add(value ? 1 : 0); // Unmapped differs from zero.
    }
    out << " ram=" << hex(ram.hash, 16) << " prgram=" << hex(prg.hash, 16);
    std::string mapper = machine.cartridge().describeMapper();
    for (char &c : mapper) {
        if (c == ' ') c = '_';
    }
    out << " mapper=" << mapper << " irq=" << (machine.cartridge().irqPending() ? 1 : 0);
    if (const auto *ppu = dynamic_cast<const NesPpu *>(&machine.ppuClock())) {
        for (uint8_t index : ppu->completedIndices()) picture.add(index);
        out << " ppu=" << hex(ppu->control(), 2) << '/' << hex(ppu->mask(), 2) << '/' << hex(ppu->status(), 2)
            << " v=" << hex(ppu->scroll().v, 4) << " t=" << hex(ppu->scroll().t, 4) << " raster=" << ppu->scanline()
            << ':' << ppu->dot() << " picture=" << hex(picture.hash, 16);
    }
    return out.str();
}

Result replay(Machine &machine, const Recording &recording, const std::vector<Checkpoint> &checkpoints) {
    prepareMachineForRecording(machine, recording);
    Result result;
    std::size_t next = 0;
    std::ostringstream out;
    const auto record = [&] {
        while (next < checkpoints.size() && checkpoints[next].frame == result.pictures) {
            out << checkpoints[next].frame << ' ' << checkpoints[next].name << ' ' << coreStatus(machine) << '\n';
            ++next;
        }
    };
    record(); // A checkpoint at frame 0 is the start state.
    for (uint64_t frame = 0; frame < recording.frames; ++frame) {
        const auto pads = recording.padsAt(frame);
        machine.setButtons(0, pads[0]);
        machine.setButtons(1, pads[1]);
        if (!machine.runUntilFrame(2 * 33248)) throw std::runtime_error("no picture within the cycle budget");
        ++result.pictures;
        record();
    }
    if (next < checkpoints.size()) {
        throw std::invalid_argument("checkpoint " + checkpoints[next].name + " at frame " +
                                    std::to_string(checkpoints[next].frame) + " is beyond the recording (" +
                                    std::to_string(recording.frames) + " frames)");
    }
    result.text = out.str();
    return result;
}

std::string firstDifference(const std::string &expected, const std::string &actual) {
    const auto a = lines(expected), b = lines(actual);
    for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        if (i >= a.size()) return "extra checkpoint: " + b[i] + '\n';
        if (i >= b.size()) return "missing checkpoint: " + a[i] + '\n';
        if (a[i] == b[i]) continue;
        const auto fa = fields(a[i]), fb = fields(b[i]);
        std::map<std::string, std::string> mapB(fb.begin(), fb.end());
        std::ostringstream report;
        report << "first difference at checkpoint " << fa[1].second << " (frame " << fa[0].second << "):\n";
        for (const auto &[key, value] : fa) {
            const auto found = mapB.find(key);
            const std::string other = found == mapB.end() ? "(missing)" : found->second;
            if (other != value) report << "  " << key << ": expected " << value << ", got " << other << '\n';
        }
        return report.str();
    }
    return {};
}
int runCommand(const std::vector<std::string> &args, std::ostream &out, std::ostream &err) {
    std::optional<std::string> rom, play, list, expect, output;
    for (std::size_t i = 0; i < args.size(); i += 2) {
        if (i + 1 >= args.size()) throw std::invalid_argument("missing value for " + args[i]);
        auto &slot = args[i] == "--rom" ? rom
                     : args[i] == "--play" ? play
                     : args[i] == "--checkpoints" ? list
                     : args[i] == "--expect" ? expect
                     : args[i] == "--out" ? output
                                          : throw std::invalid_argument("unknown option: " + args[i]);
        if (slot) throw std::invalid_argument("repeated option: " + args[i]);
        slot = args[i + 1];
    }
    if (!rom || !play || !list) throw std::invalid_argument("replay needs --rom, --play and --checkpoints");
    const auto readText = [](const std::string &path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) throw std::runtime_error("cannot open " + path);
        return std::string{std::istreambuf_iterator<char>(in), {}};
    };
    std::istringstream recordingText(readText(*play)), checkpointText(readText(*list));
    const Recording recording = parseRecording(recordingText);
    Machine machine(cartrige::loadRom(*rom), recording.region);
    const Result result = replay(machine, recording, parseCheckpoints(checkpointText));
    if (output) {
        std::ofstream file(*output, std::ios::trunc);
        file << result.text;
        if (!file) throw std::runtime_error("cannot write " + *output);
    } else {
        out << result.text;
    }
    err << "replayed " << result.pictures << " pictures\n";
    if (expect) {
        const std::string difference = firstDifference(readText(*expect), result.text);
        if (!difference.empty()) {
            err << difference;
            return 1;
        }
        err << "all checkpoints match " << *expect << '\n';
    }
    return 0;
}
} // namespace matnes::checkpoints
