#include "diagnostics.h"

#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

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
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc < 2 || (std::string_view(argv[1]) != "trace" && std::string_view(argv[1]) != "blargg")) {
            throw std::invalid_argument("usage: matnes-check trace|blargg --rom PATH --max-cycles N "
                                        "[--region ntsc|pal] [--instructions N | --reference PATH --test-mode nestest]");
        }
        const std::string_view command(argv[1]);
        std::string_view romPath;
        std::string_view referencePath;
        std::string_view testMode;
        uint64_t maxCycles = 0;
        uint64_t instructions = 3;
        bool haveInstructions = false;
        std::optional<matnes::Region> region;
        for (int i = 2; i < argc; i += 2) {
            if (i + 1 == argc) {
                throw std::invalid_argument("missing option value");
            }
            const std::string_view option(argv[i]);
            const std::string_view value(argv[i + 1]);
            if (option == "--rom" && romPath.empty()) {
                romPath = value;
            } else if (option == "--max-cycles" && maxCycles == 0) {
                maxCycles = positiveNumber(value);
            } else if (option == "--reference" && referencePath.empty()) {
                referencePath = value;
            } else if (option == "--test-mode" && testMode.empty()) {
                testMode = value;
            } else if (option == "--region" && !region) {
                region = matnes::parseRegion(value);
                if (!region) throw std::invalid_argument("--region must be ntsc or pal");
            } else if (option == "--instructions" && !haveInstructions) {
                instructions = positiveNumber(value);
                haveInstructions = true;
            } else {
                throw std::invalid_argument("unknown or repeated option: " + std::string(option));
            }
        }
        if (romPath.empty() || maxCycles == 0) {
            throw std::invalid_argument("--rom and --max-cycles are required");
        }
        if (command == "blargg" && (haveInstructions || !referencePath.empty() || !testMode.empty())) {
            throw std::invalid_argument("blargg does not accept trace/reference/test-mode options");
        }
        if ((!referencePath.empty() && (testMode != "nestest" || haveInstructions)) ||
            (referencePath.empty() && !testMode.empty())) {
            throw std::invalid_argument("reference comparison requires --test-mode nestest and no --instructions");
        }
        if (testMode == "nestest" && region && *region != matnes::Region::Ntsc) {
            throw std::invalid_argument("the nestest reference log is NTSC");
        }
        // Without --region this diagnostic tool runs NTSC; board-profile
        // detection of known dumps (B5) is not applied here.
        const auto chosen = region.value_or(matnes::Region::Ntsc);
        matnes::Machine machine(matnes::cartrige::loadRom(std::string(romPath)), chosen);
        std::cerr << "region=" << matnes::regionName(chosen) << (region ? " (explicit)" : " (default)") << '\n';
        if (command == "blargg") return report(matnes::diagnostics::runBlargg(machine, maxCycles));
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
