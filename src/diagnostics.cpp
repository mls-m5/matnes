#include "diagnostics.h"
#include "instruction-mode.h"

#include <charconv>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace matnes::diagnostics {
namespace {
uint64_t number(std::string_view text, int base) {
    uint64_t value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
        throw std::invalid_argument("invalid reference number: " + std::string(text));
    }
    return value;
}
uint8_t byteField(const std::string &line, std::string_view name) {
    const auto found = line.find(name);
    if (found == std::string::npos) throw std::invalid_argument("missing reference field " + std::string(name));
    const auto pos = found + name.size();
    if (pos + 2 > line.size() || (pos + 2 < line.size() && line[pos + 2] != ' ' && line[pos + 2] != '\r')) {
        throw std::invalid_argument("invalid reference field " + std::string(name));
    }
    return static_cast<uint8_t>(number(std::string_view(line).substr(pos, 2), 16));
}
std::string snapshot(const cpu::Cpu::InstructionTrace &trace) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << trace.pc << ':';
    if (trace.opcode) out << std::setw(2) << unsigned{*trace.opcode};
    else out << "??";
    out << " A:" << std::setw(2) << unsigned{trace.a} << " X:" << std::setw(2) << unsigned{trace.x}
        << " Y:" << std::setw(2) << unsigned{trace.y} << " P:" << std::setw(2) << unsigned{trace.p}
        << " SP:" << std::setw(2) << unsigned{trace.sp} << " CYC:" << std::dec << trace.cycle;
    return out.str();
}
void remember(Result &result, const cpu::Cpu::InstructionTrace &trace) {
    if (result.history.size() == 16) result.history.erase(result.history.begin());
    result.history.push_back(snapshot(trace));
}
std::string mismatch(const cpu::Cpu::InstructionTrace &actual, const cpu::Cpu::InstructionTrace &expected) {
    const auto difference = [](const char *name, uint64_t a, uint64_t e) {
        std::ostringstream out;
        out << name << " expected " << e << " (0x" << std::hex << e << "), actual "
            << std::dec << a << " (0x" << std::hex << a << ')';
        return out.str();
    };
    if (actual.pc != expected.pc) return difference("PC", actual.pc, expected.pc);
    if (!actual.opcode) return "opcode unavailable through side-effect-free peek";
    if (actual.opcode != expected.opcode) return difference("opcode", *actual.opcode, expected.opcode.value());
    if (actual.a != expected.a) return difference("A", actual.a, expected.a);
    if (actual.x != expected.x) return difference("X", actual.x, expected.x);
    if (actual.y != expected.y) return difference("Y", actual.y, expected.y);
    if (actual.p != expected.p) return difference("P", actual.p, expected.p);
    if (actual.sp != expected.sp) return difference("SP", actual.sp, expected.sp);
    if (actual.cycle != expected.cycle) return difference("CYC", actual.cycle, expected.cycle);
    return {};
}
std::string diagnosticText(const Machine &machine) {
    std::string text;
    for (uint16_t offset = 0; offset < 4096; ++offset) {
        const auto value = machine.cpu().peek(static_cast<uint16_t>(0x6004u + offset));
        if (!value || *value == 0) return text;
        text.push_back(static_cast<char>(*value));
    }
    return text + "\n[diagnostic text truncated at 4096 bytes]";
}
}

cpu::Cpu::InstructionTrace parseReferenceLine(const std::string &line) {
    if (line.size() < 8 || line.size() > 4096 || line[4] != ' ') {
        throw std::invalid_argument("invalid reference line length or PC column");
    }
    const auto opcodePos = line.find_first_not_of(' ', 4);
    if (opcodePos == std::string::npos || opcodePos + 2 > line.size() ||
        (opcodePos + 2 < line.size() && line[opcodePos + 2] != ' ')) {
        throw std::invalid_argument("missing reference opcode");
    }
    const auto cyclePos = line.find("CYC:");
    if (cyclePos == std::string::npos) throw std::invalid_argument("missing reference CYC");
    auto cycle = std::string_view(line).substr(cyclePos + 4);
    while (!cycle.empty() && (cycle.front() == ' ' || cycle.front() == '\t')) cycle.remove_prefix(1);
    while (!cycle.empty() && (cycle.back() == ' ' || cycle.back() == '\r' || cycle.back() == '\t')) cycle.remove_suffix(1);
    return {number(cycle, 10), static_cast<uint16_t>(number(std::string_view(line).substr(0, 4), 16)),
            static_cast<uint8_t>(number(std::string_view(line).substr(opcodePos, 2), 16)),
            byteField(line, "A:"), byteField(line, "X:"), byteField(line, "Y:"),
            byteField(line, "P:"), byteField(line, "SP:")};
}

Result compareNestest(Machine &machine, std::istream &reference, uint64_t maxCycles) {
    Result result;
    if (maxCycles == 0) { result.message = "max-cycles must be positive"; return result; }
    std::size_t lineNumber = 1;
    uint64_t firstCycle = machine.cpu().cycles();
    try {
        std::string line;
        if (!std::getline(reference, line)) throw std::invalid_argument("empty reference");
        auto expected = parseReferenceLine(line);
        if (expected.pc != 0xc000) throw std::invalid_argument("nestest test mode requires reference PC=$C000");
        machine.initializeTestState(expected);
        firstCycle = machine.cpu().cycles();
        while (true) {
            const auto actual = machine.instructionTrace();
            if (!actual) throw std::logic_error("reference comparison requires opcode-fetch boundary");
            const auto field = mismatch(*actual, expected);
            if (!field.empty()) {
                result.message = "reference line " + std::to_string(lineNumber) + ": " + field +
                    "\nexpected " + snapshot(expected) + "\nactual   " + snapshot(*actual);
                return result;
            }
            // Compare the boundary state too, but never execute a JAM opcode.
            if (cpu::instructionModes[expected.opcode.value()].instruction == cpu::Illegal) {
                if (result.instructions == 0) throw std::invalid_argument("reference has no emulated instruction prefix");
                result.outcome = Outcome::Pass;
                result.message = "reference prefix matched; stopped before unemulated opcode at line " +
                    std::to_string(lineNumber);
                return result;
            }
            remember(result, *actual);
            do {
                if (result.cycles == maxCycles) {
                    result.outcome = Outcome::Timeout;
                    result.message = "cycle limit before reference line " + std::to_string(lineNumber) + " completed";
                    return result;
                }
                machine.tick();
                result.cycles = machine.cpu().cycles() - firstCycle;
            } while (!machine.cpu().atInstructionBoundary());
            ++result.instructions;
            ++lineNumber;
            if (!std::getline(reference, line)) {
                if (!reference.eof()) throw std::runtime_error("reference read error");
                // Unofficial opcodes are emulated now, so the whole log can
                // match; anything shorter than the full nestest log is a
                // truncated reference, never a pass.
                constexpr uint64_t nestestInstructions = 8991;
                if (result.instructions != nestestInstructions) {
                    throw std::invalid_argument("reference ended after " + std::to_string(result.instructions) +
                                                " instructions; expected the complete " +
                                                std::to_string(nestestInstructions) + "-line nestest log");
                }
                result.outcome = Outcome::Pass;
                result.message = "whole reference matched (" + std::to_string(result.instructions) + " instructions)";
                return result;
            }
            expected = parseReferenceLine(line);
        }
    } catch (const std::exception &error) {
        result.cycles = machine.cpu().cycles() - firstCycle;
        result.message = "reference line " + std::to_string(lineNumber) + ": " + error.what();
        return result;
    }
}

Result runBlargg(Machine &machine, uint64_t maxCycles) {
    Result result;
    if (maxCycles == 0) { result.message = "max-cycles must be positive"; return result; }
    BlarggProtocol protocol(blarggResetDelayFor(machine.timing()));
    const uint64_t firstCycle = machine.cpu().cycles();
    try {
        while (true) {
            const bool signature = machine.cpu().peek(0x6001) == 0xde &&
                machine.cpu().peek(0x6002) == 0xb0 && machine.cpu().peek(0x6003) == 0x61;
            const auto status = machine.cpu().peek(0x6000);
            const auto action = status ? protocol.observe(signature, *status, machine.cpu().cycles()) : Action::Wait;
            if (action == Action::Pass || action == Action::Fail) {
                result.outcome = action == Action::Pass ? Outcome::Pass : Outcome::Fail;
                result.message = "Blargg status " + std::to_string(*status);
                result.text = diagnosticText(machine);
                return result;
            }
            if (action == Action::Reset) {
                machine.requestReset();
                ++result.resets;
            }
            if (result.cycles == maxCycles) {
                result.outcome = Outcome::Timeout;
                result.message = protocol.seenSignature() ? "cycle limit while Blargg test running/resetting" :
                    "cycle limit: Blargg DE B0 61 signature never observed";
                result.message += "; PC=" + std::to_string(machine.cpu().PC());
                if (protocol.seenSignature()) result.text = diagnosticText(machine);
                return result;
            }
            if (const auto trace = machine.instructionTrace()) remember(result, *trace);
            machine.tick();
            result.cycles = machine.cpu().cycles() - firstCycle;
        }
    } catch (const std::exception &error) {
        result.cycles = machine.cpu().cycles() - firstCycle;
        result.message = error.what();
        if (protocol.seenSignature()) result.text = diagnosticText(machine);
        return result;
    }
}
} // namespace matnes::diagnostics
