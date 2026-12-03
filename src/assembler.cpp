#include "assembler.h"
#include "instruction-mode.h"

#include <charconv>
#include <string_view>
#include <vector>

namespace matnes {
namespace {
using namespace cpu;
constexpr bool space(char c) { return c == ' ' || c == '\t' || c == '\r'; }
constexpr bool hexDigit(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); }
constexpr bool identifierStart(char c) { return (c >= 'A' && c <= 'Z') || c == '_'; }
constexpr bool identifierPart(char c) { return identifierStart(c) || (c >= '0' && c <= '9'); }
std::string_view trim(std::string_view text) {
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    return text;
}
std::string normalize(std::string text) {
    for (auto &c : text) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return text;
}
constexpr bool branchInstruction(Instruction instruction) {
    switch (instruction) {
    case BCC: case BCS: case BEQ: case BMI: case BNE: case BPL: case BVC: case BVS: return true;
    default: return false;
    }
}
struct Expression {
    uint16_t value = 0;
    std::size_t digits = 0;
    std::string symbol;
};
class Operand {
public:
    explicit Operand(std::string_view text) : _text(text) {}
    bool consume(char c) {
        skipSpace();
        if (_pos == _text.size() || _text[_pos] != c) return false;
        ++_pos;
        return true;
    }
    void require(char c) { if (!consume(c)) fail("expected '" + std::string(1, c) + "'"); }
    Expression expression(bool symbols) {
        skipSpace();
        if (symbols && _pos < _text.size() && identifierStart(_text[_pos])) {
            const auto begin = _pos++;
            while (_pos < _text.size() && identifierPart(_text[_pos])) ++_pos;
            return {0, 0, std::string(_text.substr(begin, _pos - begin))};
        }
        require('$');
        const auto begin = _pos;
        while (_pos < _text.size() && hexDigit(_text[_pos])) ++_pos;
        const auto digits = _pos - begin;
        if (digits == 0) fail("expected hexadecimal digits after '$'");
        if (digits > 4) fail("hexadecimal value exceeds four digits / 16-bit range");
        unsigned value = 0;
        const auto parsed = std::from_chars(_text.data() + begin, _text.data() + _pos, value, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != _text.data() + _pos || value > 0xffffu) fail("hexadecimal value outside 16-bit range");
        return {static_cast<uint16_t>(value), digits, {}};
    }
    void finish() { skipSpace(); if (_pos != _text.size()) fail("unexpected operand text"); }
    [[noreturn]] void fail(const std::string &message) const {
        throw std::invalid_argument(message + " at operand column " + std::to_string(_pos + 1));
    }
private:
    void skipSpace() { while (_pos < _text.size() && space(_text[_pos])) ++_pos; }
    std::string_view _text;
    std::size_t _pos = 0;
};
void byteValue(uint16_t value, const char *description) {
    if (value > 0xffu) throw std::invalid_argument(std::string(description) + " outside 8-bit range");
}
struct ParsedOperand {
    MemoryMode mode;
    std::optional<MemoryMode> absoluteFallback;
    std::optional<Expression> expression;
};
ParsedOperand parseOperand(std::string_view text, Instruction instruction, bool program) {
    Operand input(text);
    if (text.empty()) return {Implied, std::nullopt, std::nullopt};
    if (text == "A" && (!program || getInfoFromInstructionAndMode(instruction, Accumulator).instruction != Illegal)) {
        return {Accumulator, std::nullopt, std::nullopt};
    }
    if (input.consume('#')) {
        const auto expr = input.expression(program);
        input.finish();
        if (expr.symbol.empty()) byteValue(expr.value, "immediate value");
        return {Immediate, std::nullopt, expr};
    }
    if (input.consume('(')) {
        const auto expr = input.expression(program);
        if (input.consume(',')) {
            input.require('X'); input.require(')'); input.finish();
            if (expr.symbol.empty()) byteValue(expr.value, "indexed-indirect pointer");
            return {_IndirectX_, std::nullopt, expr};
        }
        input.require(')');
        if (input.consume(',')) {
            input.require('Y'); input.finish();
            if (expr.symbol.empty()) byteValue(expr.value, "indirect-indexed pointer");
            return {_Indirect_Y, std::nullopt, expr};
        }
        input.finish();
        return {Indirect, std::nullopt, expr};
    }
    const auto expr = input.expression(program);
    // Every symbolic memory operand is absolute, including backward references.
    // The second pass never shrinks the length based on the resolved value.
    const bool shortLiteral = expr.symbol.empty() && expr.digits <= 2;
    MemoryMode mode = shortLiteral ? ZeroPage : Absolute;
    std::optional<MemoryMode> fallback = shortLiteral ? std::optional{Absolute} : std::nullopt;
    if (input.consume(',')) {
        if (input.consume('X')) {
            mode = shortLiteral ? ZeroPageX : AbsoluteX;
            fallback = shortLiteral ? std::optional{AbsoluteX} : std::nullopt;
        } else {
            input.require('Y');
            mode = shortLiteral ? ZeroPageY : AbsoluteY;
            fallback = shortLiteral ? std::optional{AbsoluteY} : std::nullopt;
        }
    }
    input.finish();
    if (branchInstruction(instruction)) {
        if (mode != ZeroPage && mode != Absolute) input.fail("branch cannot have an index register");
        if (!program) byteValue(expr.value, "raw relative displacement");
        return {Relative, std::nullopt, expr};
    }
    return {mode, fallback, expr};
}
struct InstructionPlan {
    InstructionInfo info;
    std::optional<Expression> operand;
};
InstructionPlan planInstruction(std::string_view text, bool program) {
    const auto end = text.find_first_of(" \t\r");
    const auto mnemonic = text.substr(0, end);
    const Instruction instruction = getInstructionEnum(mnemonic);
    if (instruction == Illegal) throw std::invalid_argument("unknown mnemonic '" + std::string(mnemonic) + "'");
    text = end == std::string_view::npos ? std::string_view{} : trim(text.substr(end));
    const auto operand = parseOperand(text, instruction, program);
    auto info = getInfoFromInstructionAndMode(instruction, operand.mode);
    if (info.instruction == Illegal && operand.absoluteFallback) info = getInfoFromInstructionAndMode(instruction, *operand.absoluteFallback);
    if (info.instruction == Illegal) throw std::invalid_argument("unsupported addressing mode for " + std::string(mnemonic));
    return {info, operand.expression};
}
std::string emitInstruction(const InstructionPlan &plan, uint16_t value) {
    std::string output(1, static_cast<char>(plan.info.opCode));
    if (plan.info.instructionLength == 2) byteValue(value, "instruction operand");
    if (plan.info.instructionLength >= 2) output.push_back(static_cast<char>(getLow(value)));
    if (plan.info.instructionLength == 3) output.push_back(static_cast<char>(getHigh(value)));
    return output;
}
std::vector<Expression> dataExpressions(std::string_view text) {
    Operand input(text);
    std::vector<Expression> values;
    do { values.push_back(input.expression(true)); } while (input.consume(','));
    input.finish();
    return values;
}
uint16_t resolve(const Expression &expression, const AssemblyImage &image) {
    if (expression.symbol.empty()) return expression.value;
    const auto found = image.labels.find(expression.symbol);
    if (found == image.labels.end()) throw std::invalid_argument("unresolved label '" + expression.symbol + "'");
    return found->second;
}
struct Row {
    enum class Kind { Instruction, Bytes, Words } kind = Kind::Instruction;
    uint16_t address = 0;
    std::size_t line = 0;
    std::size_t length = 0;
    std::string source;
    InstructionPlan instruction;
    std::vector<Expression> data;
};
[[noreturn]] void sourceError(std::size_t line, const std::string &source, const std::exception &error) {
    throw std::invalid_argument("line " + std::to_string(line) + ": " + error.what() + " in '" + source + "'");
}
AssemblyImage assembleImage(std::istream &stream, uint16_t origin, unsigned capacity) {
    AssemblyImage image;
    std::vector<Row> rows;
    unsigned address = origin;
    std::size_t lineNumber = 0;
    // Pass one assigns every address and reserves all emitted bytes. The map
    // detects overlap even for zero-valued output and partially crossing ranges.
    for (std::string source; std::getline(stream, source);) {
        ++lineNumber;
        try {
            const auto normalized = normalize(source.substr(0, source.find(';')));
            auto text = trim(normalized);
            if (text.empty()) continue;
            const auto colon = text.find(':');
            if (colon != std::string_view::npos) {
                const auto label = trim(text.substr(0, colon));
                if (label.empty() || !identifierStart(label.front())) throw std::invalid_argument("invalid label name");
                for (const char c : label) if (!identifierPart(c)) throw std::invalid_argument("invalid label name");
                if (address > 0xffffu) throw std::invalid_argument("label outside 16-bit address space");
                if (!image.labels.emplace(std::string(label), static_cast<uint16_t>(address)).second) throw std::invalid_argument("duplicate label '" + std::string(label) + "'");
                text = trim(text.substr(colon + 1));
                if (text.empty()) continue;
            }
            Row row;
            row.line = lineNumber;
            row.source = source;
            if (text.front() == '.') {
                const auto end = text.find_first_of(" \t\r");
                const auto directive = text.substr(0, end);
                const auto argument = end == std::string_view::npos ? std::string_view{} : trim(text.substr(end));
                if (directive == ".ORG") {
                    Operand input(argument);
                    const auto value = input.expression(false); // Origin must be known in pass one.
                    input.finish();
                    if (image.bytes.contains(value.value)) throw std::invalid_argument("origin overlaps previously emitted address " + std::to_string(value.value));
                    address = value.value;
                    continue;
                }
                if (directive != ".BYTE" && directive != ".WORD") throw std::invalid_argument("unknown directive '" + std::string(directive) + "'");
                row.kind = directive == ".BYTE" ? Row::Kind::Bytes : Row::Kind::Words;
                row.data = dataExpressions(argument);
                const unsigned width = row.kind == Row::Kind::Bytes ? 1u : 2u;
                if (row.data.size() > 65536u / width) throw std::invalid_argument("data directive exceeds 16-bit address space");
                row.length = row.data.size() * width;
            } else {
                row.instruction = planInstruction(text, true);
                row.length = row.instruction.info.instructionLength;
            }
            if (address > capacity || row.length > capacity - address) {
                throw std::invalid_argument(capacity == 2048 ? "program exceeds 2048-byte output" : "output exceeds 16-bit address space");
            }
            row.address = static_cast<uint16_t>(address);
            for (std::size_t i = 0; i < row.length; ++i) {
                const auto target = static_cast<uint16_t>(address + i);
                if (!image.bytes.emplace(target, 0).second) throw std::invalid_argument("output overlaps previously emitted address " + std::to_string(target));
            }
            address += static_cast<unsigned>(row.length); // Bounded above by capacity (<=65536).
            rows.push_back(std::move(row));
        } catch (const std::invalid_argument &error) { sourceError(lineNumber, source, error); }
    }
    if (!stream.eof()) throw std::runtime_error("assembly input read error after line " + std::to_string(lineNumber));

    // Pass two resolves values only. Opcode, addressing mode and length have
    // already been fixed; forward references cannot move later labels.
    for (const auto &row : rows) {
        try {
            std::string bytes;
            if (row.kind == Row::Kind::Instruction) {
                uint16_t value = row.instruction.operand ? resolve(*row.instruction.operand, image) : 0;
                if (row.instruction.info.mode == Relative) {
                    const auto displacement = relativeBranchByte(row.address, value);
                    if (!displacement) throw std::invalid_argument("branch target outside -128..127 displacement range");
                    value = *displacement;
                }
                bytes = emitInstruction(row.instruction, value);
            } else {
                for (const auto &expression : row.data) {
                    const auto value = resolve(expression, image);
                    if (row.kind == Row::Kind::Bytes) byteValue(value, ".byte value");
                    bytes.push_back(static_cast<char>(getLow(value)));
                    if (row.kind == Row::Kind::Words) bytes.push_back(static_cast<char>(getHigh(value)));
                }
            }
            if (bytes.size() != row.length) throw std::logic_error("assembler pass length changed");
            for (std::size_t i = 0; i < bytes.size(); ++i) image.bytes.at(static_cast<uint16_t>(row.address + i)) = static_cast<uint8_t>(bytes[i]);
        } catch (const std::invalid_argument &error) { sourceError(row.line, row.source, error); }
    }
    return image;
}
} // namespace

std::string translateAssemblyLine(const std::string line) {
    try {
        const auto normalized = normalize(line.substr(0, line.find(';')));
        const auto text = trim(normalized);
        if (text.empty()) return {};
        const auto plan = planInstruction(text, false);
        return emitInstruction(plan, plan.operand ? plan.operand->value : 0);
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(std::string(error.what()) + " in '" + line + "'");
    }
}

AssemblyImage assembleProgram(std::istream &stream, uint16_t origin) {
    return assembleImage(stream, origin, 65536);
}

AssembledMemoryT assembleCode(std::istream &stream) {
    const auto image = assembleImage(stream, 0, 2048);
    AssembledMemoryT memory{};
    for (const auto &[address, value] : image.bytes) memory.at(address) = value;
    return memory;
}
} // namespace matnes
