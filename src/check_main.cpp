#include "diagnostics.h"
#include "nes_ppu.h"
#include "apu2a03.h"
#include "board_profile.h"

#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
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
                                        "[--instructions N | --reference PATH --test-mode nestest] "
                                        "[--board nrom|fme7|5b [--region ntsc|pal] [--prg-ram-kib N]]");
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
            } else if (option == "--instructions" && !haveInstructions) {
                instructions = positiveNumber(value);
                haveInstructions = true;
            } else if (option == "--board" && !board) {
                board = matnes::parseBoardType(value);
                if (!board) throw std::invalid_argument("--board must be nrom, fme7 or 5b");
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
        if ((region || prgRamKiB) && !board) {
            throw std::invalid_argument("--region and --prg-ram-kib refine an explicit --board profile");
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
        const auto machineRegion = cartridge->profile()->region;
        matnes::Machine machine(std::move(cartridge), std::make_unique<matnes::NesPpu>(),
                                std::make_unique<matnes::Apu2A03>(machineRegion));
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
