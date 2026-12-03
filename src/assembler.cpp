#include "assembler.h"
#include "instruction-mode.h"

#include <charconv>
#include <optional>
#include <string_view>

namespace matnes {
namespace {
using namespace cpu;
constexpr bool space(char c) { return c == ' ' || c == '\t' || c == '\r'; }
constexpr bool hexDigit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
}
constexpr bool branchInstruction(Instruction instruction) {
    switch (instruction) {
    case BCC: case BCS: case BEQ: case BMI: case BNE: case BPL: case BVC: case BVS: return true;
    default: return false;
    }
}
struct Number { uint16_t value; std::size_t digits; };
class Operand {
public:
    explicit Operand(std::string_view text) : _text(text) {}
    bool consume(char c) {
        skipSpace();
        if (_pos == _text.size() || _text[_pos] != c) return false;
        ++_pos;
        return true;
    }
    void require(char c) {
        if (!consume(c)) fail("expected '" + std::string(1, c) + "'");
    }
    Number hex() {
        require('$');
        const auto begin = _pos;
        while (_pos < _text.size() && hexDigit(_text[_pos])) ++_pos;
        const auto digits = _pos - begin;
        if (digits == 0) fail("expected hexadecimal digits after '$'");
        if (digits > 4) fail("hexadecimal value exceeds four digits / 16-bit range");
        unsigned value = 0;
        const auto parsed = std::from_chars(_text.data() + begin, _text.data() + _pos, value, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != _text.data() + _pos || value > 0xffffu) {
            fail("hexadecimal value outside 16-bit range");
        }
        return {static_cast<uint16_t>(value), digits};
    }
    void finish() {
        skipSpace();
        if (_pos != _text.size()) fail("unexpected operand text");
    }
    [[noreturn]] void fail(const std::string &message) const {
        throw std::invalid_argument(message + " at operand column " + std::to_string(_pos + 1));
    }
private:
    void skipSpace() { while (_pos < _text.size() && space(_text[_pos])) ++_pos; }
    std::string_view _text;
    std::size_t _pos = 0;
};
struct ParsedOperand {
    MemoryMode mode;
    std::optional<MemoryMode> absoluteFallback;
    uint16_t value = 0;
};
ParsedOperand parseOperand(std::string_view text, Instruction instruction) {
    Operand input(text);
    if (text.empty()) return {Implied, std::nullopt};
    if (input.consume('A')) { input.finish(); return {Accumulator, std::nullopt}; }
    if (input.consume('#')) {
        const auto number = input.hex();
        input.finish();
        if (number.value > 0xffu) input.fail("immediate value outside 8-bit range");
        return {Immediate, std::nullopt, number.value};
    }
    if (input.consume('(')) {
        const auto number = input.hex();
        if (input.consume(',')) {
            input.require('X'); input.require(')'); input.finish();
            if (number.value > 0xffu) input.fail("indexed-indirect pointer outside zero page");
            return {_IndirectX_, std::nullopt, number.value};
        }
        input.require(')');
        if (input.consume(',')) {
            input.require('Y'); input.finish();
            if (number.value > 0xffu) input.fail("indirect-indexed pointer outside zero page");
            return {_Indirect_Y, std::nullopt, number.value};
        }
        input.finish();
        return {Indirect, std::nullopt, number.value};
    }
    const auto number = input.hex();
    MemoryMode mode = number.digits <= 2 ? ZeroPage : Absolute;
    std::optional<MemoryMode> fallback = number.digits <= 2 ? std::optional{Absolute} : std::nullopt;
    if (input.consume(',')) {
        if (input.consume('X')) {
            mode = number.digits <= 2 ? ZeroPageX : AbsoluteX;
            fallback = number.digits <= 2 ? std::optional{AbsoluteX} : std::nullopt;
        } else {
            input.require('Y');
            mode = number.digits <= 2 ? ZeroPageY : AbsoluteY;
            fallback = number.digits <= 2 ? std::optional{AbsoluteY} : std::nullopt;
        }
    }
    input.finish();
    if (branchInstruction(instruction)) {
        if (mode != ZeroPage && mode != Absolute) input.fail("branch cannot have an index register");
        if (number.value > 0xffu) input.fail("raw relative displacement outside 8-bit range");
        return {Relative, std::nullopt, number.value};
    }
    return {mode, fallback, number.value};
}
} // namespace

std::string translateAssemblyLine(const std::string line) {
    try {
        std::string normalized = line;
        for (auto &c : normalized) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        }
        std::string_view text(normalized);
        while (!text.empty() && space(text.front())) text.remove_prefix(1);
        while (!text.empty() && space(text.back())) text.remove_suffix(1);
        if (text.empty()) return {}; // Intentionally blank, not an unknown instruction.
        const auto end = text.find_first_of(" \t\r");
        const auto mnemonic = text.substr(0, end);
        const Instruction instruction = getInstructionEnum(mnemonic);
        if (instruction == Illegal) throw std::invalid_argument("unknown mnemonic '" + std::string(mnemonic) + "'");
        if (end == std::string_view::npos) text = {};
        else {
            text.remove_prefix(end);
            while (!text.empty() && space(text.front())) text.remove_prefix(1);
        }
        const auto operand = parseOperand(text, instruction);
        auto info = getInfoFromInstructionAndMode(instruction, operand.mode);
        if (info.instruction == Illegal && operand.absoluteFallback) {
            info = getInfoFromInstructionAndMode(instruction, *operand.absoluteFallback);
        }
        if (info.instruction == Illegal) {
            throw std::invalid_argument("unsupported addressing mode for " + std::string(mnemonic));
        }
        std::string output;
        output.push_back(static_cast<char>(info.opCode));
        if (info.instructionLength >= 2) output.push_back(static_cast<char>(getLow(operand.value)));
        if (info.instructionLength == 3) output.push_back(static_cast<char>(getHigh(operand.value)));
        return output;
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(std::string(error.what()) + " in '" + line + "'");
    }
}

AssembledMemoryT assembleCode(std::istream &stream) {
    AssembledMemoryT memory{};
    std::size_t address = 0;
    std::size_t lineNumber = 0;
    for (std::string line; std::getline(stream, line);) {
        ++lineNumber;
        try {
            const auto raw = translateAssemblyLine(line);
            if (raw.size() > memory.size() - address) {
                throw std::invalid_argument("program exceeds 2048-byte output in '" + line + "'");
            }
            for (const char byte : raw) memory[address++] = static_cast<uint8_t>(byte);
        } catch (const std::invalid_argument &error) {
            throw std::invalid_argument("line " + std::to_string(lineNumber) + ": " + error.what());
        }
    }
    if (!stream.eof()) throw std::runtime_error("assembly input read error after line " + std::to_string(lineNumber));
    return memory;
}
} // namespace matnes
