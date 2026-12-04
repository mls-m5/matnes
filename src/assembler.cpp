#include "assembler.h"
#include "instruction-mode.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <set>
#include <string_view>
#include <vector>

namespace matnes {
namespace {
using namespace cpu;
namespace fs = std::filesystem;
constexpr bool space(char c) { return c == ' ' || c == '\t' || c == '\r'; }
constexpr bool hexDigit(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); }
constexpr bool identifierStart(char c) { return (c >= 'A' && c <= 'Z') || c == '_'; }
constexpr bool identifierPart(char c) { return identifierStart(c) || (c >= '0' && c <= '9'); }
constexpr char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }
std::string_view trim(std::string_view text) {
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    return text;
}
std::string normalize(std::string text) {
    for (auto &c : text) c = upper(c);
    return text;
}
constexpr bool branchInstruction(Instruction instruction) {
    switch (instruction) {
    case BCC: case BCS: case BEQ: case BMI: case BNE: case BPL: case BVC: case BVS: return true;
    default: return false;
    }
}
void byteValue(int64_t value, const char *description) {
    if (value < 0 || value > 0xff) throw std::invalid_argument(std::string(description) + " outside 8-bit range");
}
void wordValue(int64_t value, const char *description) {
    if (value < 0 || value > 0xffff) throw std::invalid_argument(std::string(description) + " outside 16-bit range");
}

// ---------------------------------------------------------------------------
// ASM1 originless single-line API: numeric hex operands only, raw branch bytes.
// ---------------------------------------------------------------------------
struct LegacyValue {
    uint16_t value = 0;
    std::size_t digits = 0;
};
class LegacyOperand {
public:
    explicit LegacyOperand(std::string_view text) : _text(text) {}
    bool consume(char c) {
        skipSpace();
        if (_pos == _text.size() || _text[_pos] != c) return false;
        ++_pos;
        return true;
    }
    void require(char c) { if (!consume(c)) fail("expected '" + std::string(1, c) + "'"); }
    LegacyValue value() {
        skipSpace();
        require('$');
        const auto begin = _pos;
        while (_pos < _text.size() && hexDigit(_text[_pos])) ++_pos;
        const auto digits = _pos - begin;
        if (digits == 0) fail("expected hexadecimal digits after '$'");
        if (digits > 4) fail("hexadecimal value exceeds four digits / 16-bit range");
        unsigned value = 0;
        std::from_chars(_text.data() + begin, _text.data() + _pos, value, 16);
        return {static_cast<uint16_t>(value), digits};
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
struct LegacyPlan {
    InstructionInfo info;
    uint16_t value = 0;
};
LegacyPlan planLegacyInstruction(std::string_view text) {
    const auto end = text.find_first_of(" \t\r");
    const auto mnemonic = text.substr(0, end);
    const Instruction instruction = getInstructionEnum(mnemonic);
    if (instruction == Illegal) throw std::invalid_argument("unknown mnemonic '" + std::string(mnemonic) + "'");
    text = end == std::string_view::npos ? std::string_view{} : trim(text.substr(end));
    LegacyOperand input(text);
    MemoryMode mode = Implied;
    std::optional<MemoryMode> fallback;
    LegacyValue value;
    if (text.empty()) {
        mode = Implied;
    } else if (text == "A") {
        mode = Accumulator;
    } else if (input.consume('#')) {
        value = input.value();
        input.finish();
        byteValue(value.value, "immediate value");
        mode = Immediate;
    } else if (input.consume('(')) {
        value = input.value();
        if (input.consume(',')) {
            input.require('X'); input.require(')'); input.finish();
            byteValue(value.value, "indexed-indirect pointer");
            mode = _IndirectX_;
        } else {
            input.require(')');
            if (input.consume(',')) {
                input.require('Y'); input.finish();
                byteValue(value.value, "indirect-indexed pointer");
                mode = _Indirect_Y;
            } else {
                input.finish();
                mode = Indirect;
            }
        }
    } else {
        value = input.value();
        const bool shortLiteral = value.digits <= 2;
        mode = shortLiteral ? ZeroPage : Absolute;
        fallback = shortLiteral ? std::optional{Absolute} : std::nullopt;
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
            byteValue(value.value, "raw relative displacement");
            mode = Relative;
            fallback.reset();
        }
    }
    auto info = getInfoFromInstructionAndMode(instruction, mode);
    if (info.instruction == Illegal && fallback) info = getInfoFromInstructionAndMode(instruction, *fallback);
    if (info.instruction == Illegal) throw std::invalid_argument("unsupported addressing mode for " + std::string(mnemonic));
    return {info, value.value};
}
std::string emitInstruction(const InstructionInfo &info, int64_t value) {
    std::string output(1, static_cast<char>(info.opCode));
    if (info.instructionLength == 2) byteValue(value, "instruction operand");
    if (info.instructionLength == 3) wordValue(value, "instruction operand");
    const auto word = static_cast<uint16_t>(value);
    if (info.instructionLength >= 2) output.push_back(static_cast<char>(getLow(word)));
    if (info.instructionLength == 3) output.push_back(static_cast<char>(getHigh(word)));
    return output;
}

// ---------------------------------------------------------------------------
// Program assembler (ASM2..ASM4): two passes over the include-expanded source.
// ---------------------------------------------------------------------------
struct SourceLine {
    std::shared_ptr<const fs::path> file; // Null for an unnamed stream.
    fs::path directory;                   // Base for .include/.incbin.
    std::size_t line = 0;
    std::string text;
};
[[noreturn]] void sourceError(const SourceLine &where, const std::exception &error) {
    std::string prefix = where.file ? where.file->string() + ": " : std::string{};
    throw std::invalid_argument(prefix + "line " + std::to_string(where.line) + ": " + error.what() + " in '" +
                                where.text + "'");
}

// Index of `wanted` outside string and character literals, or npos.
std::size_t findOutsideQuotes(std::string_view text, char wanted) {
    char quote = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote != 0) {
            if (c == '\\' && i + 1 < text.size()) ++i;
            else if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == wanted) {
            return i;
        }
    }
    return std::string_view::npos;
}

struct Token {
    enum class Kind { Identifier, Local, Number, String, Punct, End } kind = Kind::End;
    std::string text; // Identifiers uppercased; strings raw; punctuation as written.
    int64_t value = 0;
    bool hexLiteral = false;
    std::size_t digits = 0;
};

char escapedChar(std::string_view text, std::size_t &pos) {
    if (pos >= text.size()) throw std::invalid_argument("unterminated literal");
    char c = text[pos++];
    if (c != '\\') return c;
    if (pos >= text.size()) throw std::invalid_argument("unterminated escape");
    c = text[pos++];
    switch (c) {
    case 'n': return '\n';
    case 'r': return '\r';
    case 't': return '\t';
    case '0': return '\0';
    case '\\': case '"': case '\'': return c;
    default: throw std::invalid_argument(std::string("unknown escape '\\") + c + "'");
    }
}

std::vector<Token> tokenize(std::string_view text) {
    std::vector<Token> tokens;
    std::size_t pos = 0;
    while (true) {
        while (pos < text.size() && space(text[pos])) ++pos;
        if (pos == text.size()) break;
        const char c = text[pos];
        Token token;
        if (c == '$') {
            const auto begin = ++pos;
            while (pos < text.size() && hexDigit(upper(text[pos]))) ++pos;
            const auto digits = pos - begin;
            if (digits == 0) throw std::invalid_argument("expected hexadecimal digits after '$'");
            if (digits > 4) throw std::invalid_argument("hexadecimal value exceeds four digits / 16-bit range");
            unsigned value = 0;
            std::from_chars(text.data() + begin, text.data() + pos, value, 16);
            token = {Token::Kind::Number, std::string(text.substr(begin - 1, digits + 1)), value, true, digits};
        } else if (c == '%') {
            ++pos;
            int64_t value = 0;
            std::size_t digits = 0;
            while (pos < text.size() && (text[pos] == '0' || text[pos] == '1' || text[pos] == '_')) {
                if (text[pos] != '_') {
                    value = value * 2 + (text[pos] - '0');
                    if (++digits > 16) throw std::invalid_argument("binary value exceeds 16 bits");
                }
                ++pos;
            }
            if (digits == 0) throw std::invalid_argument("expected binary digits after '%'");
            token = {Token::Kind::Number, "%", value, false, digits};
        } else if (c >= '0' && c <= '9') {
            int64_t value = 0;
            const auto begin = pos;
            while (pos < text.size() && ((text[pos] >= '0' && text[pos] <= '9') || text[pos] == '_')) {
                if (text[pos] != '_') {
                    value = value * 10 + (text[pos] - '0');
                    if (value > 0xffffffffLL) throw std::invalid_argument("decimal value too large");
                }
                ++pos;
            }
            if (pos < text.size() && identifierStart(upper(text[pos]))) {
                throw std::invalid_argument("invalid number '" + std::string(text.substr(begin, pos - begin + 1)) + "'");
            }
            token = {Token::Kind::Number, std::string(text.substr(begin, pos - begin)), value, false, pos - begin};
        } else if (c == '\'') {
            ++pos;
            const char value = escapedChar(text, pos);
            if (pos >= text.size() || text[pos] != '\'') throw std::invalid_argument("character literal must hold one character");
            ++pos;
            if (static_cast<unsigned char>(value) > 0x7f) throw std::invalid_argument("character literal is not ASCII");
            token = {Token::Kind::Number, "'", static_cast<unsigned char>(value), false, 0};
        } else if (c == '"') {
            ++pos;
            std::string value;
            while (true) {
                if (pos >= text.size()) throw std::invalid_argument("unterminated string");
                if (text[pos] == '"') { ++pos; break; }
                const char ch = escapedChar(text, pos);
                if (static_cast<unsigned char>(ch) > 0x7f) throw std::invalid_argument("string is not ASCII");
                value.push_back(ch);
            }
            token = {Token::Kind::String, value, 0, false, 0};
        } else if (identifierStart(upper(c)) || c == '@') {
            const bool local = c == '@';
            if (local) ++pos;
            const auto begin = pos;
            while (pos < text.size() && identifierPart(upper(text[pos]))) ++pos;
            if (pos == begin || !identifierStart(upper(text[begin]))) throw std::invalid_argument("invalid local label name");
            token = {local ? Token::Kind::Local : Token::Kind::Identifier, normalize(std::string(text.substr(begin, pos - begin))), 0, false, 0};
        } else if ((c == '<' || c == '>') && pos + 1 < text.size() && text[pos + 1] == c) {
            token = {Token::Kind::Punct, std::string(2, c), 0, false, 0};
            pos += 2;
        } else if (std::string_view("+-*/&|^()#,<>=").find(c) != std::string_view::npos) {
            token = {Token::Kind::Punct, std::string(1, c), 0, false, 0};
            ++pos;
        } else {
            throw std::invalid_argument(std::string("unexpected character '") + c + "'");
        }
        tokens.push_back(std::move(token));
    }
    tokens.push_back({});
    return tokens;
}

struct Expr;
using ExprPtr = std::shared_ptr<const Expr>;
struct Expr {
    enum class Kind { Number, Symbol, Unary, Binary } kind = Kind::Number;
    std::string op;      // Unary: - < >   Binary: + - * / & | ^ << >>
    int64_t value = 0;
    bool hexLiteral = false;
    std::size_t digits = 0;
    std::string name;    // Qualified symbol name.
    std::string display; // As written, for diagnostics.
    ExprPtr a, b;
};

// Returns nullopt for a symbol whose value is not available (yet).
using Lookup = std::function<std::optional<int64_t>(const Expr &)>;

std::optional<int64_t> evaluate(const Expr &expr, const Lookup &lookup) {
    switch (expr.kind) {
    case Expr::Kind::Number: return expr.value;
    case Expr::Kind::Symbol: return lookup(expr);
    case Expr::Kind::Unary: {
        const auto value = evaluate(*expr.a, lookup);
        if (!value) return std::nullopt;
        if (expr.op == "-") return -*value;
        if (*value < 0 || *value > 0xffff) throw std::invalid_argument("low/high byte operand outside 16-bit range");
        return expr.op == "<" ? (*value & 0xff) : ((*value >> 8) & 0xff);
    }
    case Expr::Kind::Binary: {
        const auto left = evaluate(*expr.a, lookup);
        const auto right = evaluate(*expr.b, lookup);
        if (!left || !right) return std::nullopt;
        const int64_t l = *left;
        const int64_t r = *right;
        int64_t result = 0;
        if (expr.op == "+") result = l + r;
        else if (expr.op == "-") result = l - r;
        else if (expr.op == "*") result = l * r;
        else if (expr.op == "/") {
            if (r == 0) throw std::invalid_argument("division by zero");
            result = l / r;
        } else if (expr.op == "&") result = l & r;
        else if (expr.op == "|") result = l | r;
        else if (expr.op == "^") result = l ^ r;
        else {
            if (r < 0 || r > 32) throw std::invalid_argument("shift count outside 0..32");
            result = expr.op == "<<" ? l << r : l >> r;
        }
        if (result > 0xffffffffLL || result < -0xffffffffLL) throw std::invalid_argument("expression value too large");
        return result;
    }
    }
    return std::nullopt;
}

bool referencesLabel(const Expr &expr, const std::function<bool(const std::string &)> &isLabel) {
    if (expr.kind == Expr::Kind::Symbol) return isLabel(expr.name);
    return (expr.a && referencesLabel(*expr.a, isLabel)) || (expr.b && referencesLabel(*expr.b, isLabel));
}

class Parser {
public:
    Parser(std::vector<Token> tokens, std::string scope) : _tokens(std::move(tokens)), _scope(std::move(scope)) {}
    const Token &peek() const { return _tokens[_pos]; }
    bool atEnd() const { return peek().kind == Token::Kind::End; }
    bool punct(std::string_view p) const { return peek().kind == Token::Kind::Punct && peek().text == p; }
    bool consume(std::string_view p) {
        if (!punct(p)) return false;
        ++_pos;
        return true;
    }
    void require(std::string_view p) {
        if (!consume(p)) throw std::invalid_argument("expected '" + std::string(p) + "'");
    }
    bool consumeRegister(char reg) {
        if (peek().kind != Token::Kind::Identifier || peek().text != std::string(1, reg)) return false;
        ++_pos;
        return true;
    }
    void requireRegister(char reg) {
        if (!consumeRegister(reg)) throw std::invalid_argument(std::string("expected '") + reg + "'");
    }
    void finish() const {
        if (!atEnd()) throw std::invalid_argument("unexpected operand text");
    }
    std::optional<std::string> string() {
        if (peek().kind != Token::Kind::String) return std::nullopt;
        return _tokens[_pos++].text;
    }
    ExprPtr expression() { return binary(0); }

private:
    static int precedence(const std::string &op) {
        if (op == "|") return 1;
        if (op == "^") return 2;
        if (op == "&") return 3;
        if (op == "<<" || op == ">>") return 4;
        if (op == "+" || op == "-") return 5;
        if (op == "*" || op == "/") return 6;
        return -1;
    }
    ExprPtr binary(int minimum) {
        auto left = unary();
        while (peek().kind == Token::Kind::Punct) {
            const auto op = peek().text;
            const int level = precedence(op);
            if (level < 0 || level < minimum) break;
            ++_pos;
            auto right = binary(level + 1);
            auto node = std::make_shared<Expr>();
            node->kind = Expr::Kind::Binary;
            node->op = op;
            node->a = left;
            node->b = right;
            left = node;
        }
        return left;
    }
    ExprPtr unary() {
        if (punct("-") || punct("<") || punct(">")) {
            const auto op = _tokens[_pos++].text;
            auto node = std::make_shared<Expr>();
            node->kind = Expr::Kind::Unary;
            node->op = op;
            node->a = unary();
            return node;
        }
        return primary();
    }
    ExprPtr primary() {
        const Token &token = peek();
        auto node = std::make_shared<Expr>();
        switch (token.kind) {
        case Token::Kind::Number:
            node->value = token.value;
            node->hexLiteral = token.hexLiteral;
            node->digits = token.digits;
            ++_pos;
            return node;
        case Token::Kind::Identifier:
            node->kind = Expr::Kind::Symbol;
            node->name = token.text;
            node->display = token.text;
            ++_pos;
            return node;
        case Token::Kind::Local:
            node->kind = Expr::Kind::Symbol;
            node->name = _scope + "@" + token.text;
            node->display = "@" + token.text;
            ++_pos;
            return node;
        case Token::Kind::Punct:
            if (token.text == "(") {
                ++_pos;
                auto inner = expression();
                require(")");
                return inner;
            }
            break;
        default:
            break;
        }
        if (token.kind == Token::Kind::End) throw std::invalid_argument("expected an expression");
        throw std::invalid_argument("unexpected '" + token.text + "' in expression");
    }
    std::vector<Token> _tokens;
    std::string _scope;
    std::size_t _pos = 0;
};

struct DataItem {
    ExprPtr expr;     // Either an expression...
    std::string text; // ...or literal bytes (strings, .incbin).
};
struct Row {
    enum class Kind { Instruction, Bytes, Words, Fill } kind = Kind::Instruction;
    int segment = -1; // CODE (-1), CHR (-2) or a PRG bank number.
    uint16_t address = 0;
    std::size_t length = 0;
    SourceLine where;
    InstructionInfo info{};
    ExprPtr operand;
    std::vector<DataItem> data;
    ExprPtr fill;
};
struct Symbol {
    bool label = false;
    std::optional<int64_t> value;
    ExprPtr expr; // Constant definition still to be resolved.
    SourceLine where;
};

class ProgramAssembler {
public:
    ProgramAssembler(uint16_t origin, unsigned capacity) : _address(origin), _capacity(capacity), _codeCapacity(capacity) {}

    AssemblyImage run(std::istream &stream, std::optional<fs::path> sourcePath) {
        std::vector<SourceLine> lines;
        std::vector<fs::path> stack;
        std::shared_ptr<const fs::path> name;
        fs::path directory = fs::current_path();
        if (sourcePath) {
            name = std::make_shared<const fs::path>(*sourcePath);
            directory = sourcePath->parent_path().empty() ? fs::current_path() : sourcePath->parent_path();
            stack.push_back(canonicalOrSelf(*sourcePath));
        }
        expand(stream, name, directory, stack, lines);
        for (const auto &line : lines) {
            try { passOne(line); } catch (const std::invalid_argument &error) { sourceError(line, error); }
        }
        for (const auto &row : _rows) {
            try { passTwo(row); } catch (const std::invalid_argument &error) { sourceError(row.where, error); }
        }
        for (auto &[symbolName, symbol] : _symbols) {
            if (symbol.label) continue;
            try {
                _image.constants[symbolName] = resolveConstant(symbolName);
            } catch (const std::invalid_argument &error) { sourceError(symbol.where, error); }
        }
        return std::move(_image);
    }

private:
    static fs::path canonicalOrSelf(const fs::path &path) {
        std::error_code error;
        auto canonical = fs::weakly_canonical(path, error);
        return error ? path : canonical;
    }

    // Replace `.include "file"` lines by the file's lines, relative to the
    // including file, rejecting cycles.
    void expand(std::istream &stream, const std::shared_ptr<const fs::path> &file, const fs::path &directory,
                std::vector<fs::path> &stack, std::vector<SourceLine> &out) {
        std::size_t lineNumber = 0;
        for (std::string text; std::getline(stream, text);) {
            ++lineNumber;
            SourceLine line{file, directory, lineNumber, text};
            const auto code = trim(std::string_view(text).substr(0, findOutsideQuotes(text, ';')));
            if (normalize(std::string(code.substr(0, std::min<std::size_t>(code.size(), 8)))) == ".INCLUDE" &&
                (code.size() == 8 || space(code[8]) || code[8] == '"')) {
                try {
                    Parser parser(tokenize(code.substr(8)), {});
                    const auto target = parser.string();
                    if (!target) throw std::invalid_argument(".include expects a quoted file name");
                    parser.finish();
                    const fs::path path = directory / *target;
                    const auto canonical = canonicalOrSelf(path);
                    if (std::find(stack.begin(), stack.end(), canonical) != stack.end()) {
                        std::string chain;
                        for (const auto &entry : stack) chain += entry.string() + " -> ";
                        throw std::invalid_argument("include cycle: " + chain + canonical.string());
                    }
                    if (stack.size() >= 32) throw std::invalid_argument("includes nested deeper than 32 levels");
                    std::ifstream included(path);
                    if (!included) throw std::invalid_argument("cannot open include file '" + path.string() + "'");
                    stack.push_back(canonical);
                    expand(included, std::make_shared<const fs::path>(path), path.parent_path(), stack, out);
                    stack.pop_back();
                } catch (const std::invalid_argument &error) {
                    if (std::string_view(error.what()).find(": line ") != std::string_view::npos ||
                        std::string_view(error.what()).rfind("line ", 0) == 0) {
                        throw; // Already located inside the included file.
                    }
                    sourceError(line, error);
                }
                continue;
            }
            out.push_back(std::move(line));
        }
        if (!stream.eof()) {
            throw std::runtime_error("assembly input read error after line " + std::to_string(lineNumber) +
                                     (file ? " of " + file->string() : std::string{}));
        }
    }

    std::optional<int64_t> knownValue(const Expr &symbol, bool labelsAllowed) const {
        const auto found = _symbols.find(symbol.name);
        if (found == _symbols.end()) return std::nullopt;
        if (found->second.label && !labelsAllowed) return std::nullopt;
        return found->second.value;
    }
    std::optional<int64_t> passOneValue(const ExprPtr &expr) const {
        return evaluate(*expr, [this](const Expr &symbol) { return knownValue(symbol, true); });
    }
    int64_t requiredPassOne(const ExprPtr &expr, const char *what) const {
        const auto value = passOneValue(expr);
        if (!value) throw std::invalid_argument(std::string(what) + " must be known in the first pass");
        return *value;
    }

    int64_t resolveConstant(const std::string &symbolName) {
        auto &symbol = _symbols.at(symbolName);
        if (symbol.value) return *symbol.value;
        if (!_resolving.insert(symbolName).second) throw std::invalid_argument("circular definition of '" + symbolName + "'");
        const auto value = evaluate(*symbol.expr, [this](const Expr &s) { return std::optional{finalValue(s)}; });
        _resolving.erase(symbolName);
        symbol.value = *value;
        return *value;
    }
    int64_t finalValue(const Expr &symbol) {
        const auto found = _symbols.find(symbol.name);
        if (found == _symbols.end()) throw std::invalid_argument("unresolved label '" + symbol.display + "'");
        if (found->second.label) return *found->second.value;
        return resolveConstant(symbol.name);
    }
    int64_t passTwoValue(const ExprPtr &expr) {
        return *evaluate(*expr, [this](const Expr &symbol) { return std::optional{finalValue(symbol)}; });
    }

    void define(const std::string &symbolName, Symbol symbol, bool isLabel) {
        if (_symbols.contains(symbolName)) {
            throw std::invalid_argument(std::string(isLabel ? "duplicate label '" : "duplicate symbol '") + symbolName + "'");
        }
        _symbols.emplace(symbolName, std::move(symbol));
    }

    static void validIdentifier(std::string_view name, const char *what) {
        if (name.empty() || !identifierStart(name.front())) throw std::invalid_argument(std::string("invalid ") + what + " name");
        for (const char c : name) if (!identifierPart(c)) throw std::invalid_argument(std::string("invalid ") + what + " name");
    }

    void passOne(const SourceLine &line) {
        std::string_view text = trim(std::string_view(line.text).substr(0, findOutsideQuotes(line.text, ';')));
        if (text.empty()) return;
        const auto colon = findOutsideQuotes(text, ':');
        if (colon != std::string_view::npos) {
            const auto raw = normalize(std::string(trim(text.substr(0, colon))));
            const bool local = !raw.empty() && raw.front() == '@';
            validIdentifier(local ? std::string_view(raw).substr(1) : std::string_view(raw), "label");
            if (_address > 0xffffu) throw std::invalid_argument("label outside 16-bit address space");
            const auto qualified = local ? _scope + raw : raw;
            define(qualified, Symbol{true, _address, nullptr, line}, true);
            _image.labels.emplace(qualified, static_cast<uint16_t>(_address));
            if (!local) _scope = raw;
            text = trim(text.substr(colon + 1));
            if (text.empty()) return;
        }
        const auto equals = findOutsideQuotes(text, '=');
        if (equals != std::string_view::npos) {
            const auto symbolName = normalize(std::string(trim(text.substr(0, equals))));
            validIdentifier(symbolName, "constant");
            Parser parser(tokenize(text.substr(equals + 1)), _scope);
            auto expr = parser.expression();
            parser.finish();
            define(symbolName, Symbol{false, passOneValue(expr), expr, line}, false);
            return;
        }
        Row row;
        row.where = line;
        if (text.front() == '.') {
            const auto end = text.find_first_of(" \t\r\"");
            const auto directive = normalize(std::string(text.substr(0, end)));
            Parser parser(tokenize(end == std::string_view::npos ? std::string_view{} : text.substr(end)), _scope);
            if (directive == ".SEGMENT") {
                const auto name = parser.string();
                if (!name) throw std::invalid_argument(".segment expects \"CODE\", \"CHR\" or \"BANKn\"");
                parser.finish();
                const auto segment = normalize(*name);
                int id = 0;
                if (segment == "CODE") {
                    id = codeSegment;
                } else if (segment == "CHR") {
                    id = chrSegment;
                } else if (segment.rfind("BANK", 0) == 0 && segment.size() > 4 && segment.size() <= 6 &&
                           segment.find_first_not_of("0123456789", 4) == std::string::npos) {
                    id = std::stoi(segment.substr(4));
                    if (id > 63) throw std::invalid_argument("bank segments are BANK0..BANK63");
                } else {
                    throw std::invalid_argument("unknown segment '" + *name + "'; use \"CODE\", \"CHR\" or \"BANKn\"");
                }
                if (id != _segment) {
                    _segmentAddress[_segment] = _address;
                    _segment = id;
                    const auto found = _segmentAddress.find(id);
                    _address = found != _segmentAddress.end() ? found->second : (id >= 0 ? 0x8000u : 0u);
                    _capacity = id == chrSegment ? 0x2000u : (id == codeSegment ? _codeCapacity : 0x10000u);
                }
                return;
            }
            if (directive == ".ORG") {
                const auto value = requiredPassOne(parser.expression(), "origin");
                parser.finish();
                wordValue(value, "origin");
                if (_segment == chrSegment && value >= 0x2000) throw std::invalid_argument("CHR origin outside $0000..1FFF");
                if (output().contains(static_cast<uint16_t>(value))) {
                    throw std::invalid_argument("origin overlaps previously emitted address " + std::to_string(value));
                }
                _address = static_cast<unsigned>(value);
                return;
            }
            if (directive == ".BYTE" || directive == ".WORD" || directive == ".ASCII") {
                row.kind = directive == ".WORD" ? Row::Kind::Words : Row::Kind::Bytes;
                const unsigned width = directive == ".WORD" ? 2u : 1u;
                std::size_t length = 0;
                do {
                    if (auto text = parser.string()) {
                        if (width == 2) throw std::invalid_argument(".word does not accept strings");
                        length += text->size();
                        row.data.push_back({nullptr, *text});
                    } else {
                        if (directive == ".ASCII") throw std::invalid_argument(".ascii expects quoted strings");
                        row.data.push_back({parser.expression(), {}});
                        length += width;
                    }
                    if (length > 65536u) throw std::invalid_argument("data directive exceeds 16-bit address space");
                } while (parser.consume(","));
                parser.finish();
                row.length = length;
            } else if (directive == ".RES" || directive == ".ALIGN") {
                const auto amount = requiredPassOne(parser.expression(), directive == ".RES" ? ".res size" : ".align boundary");
                ExprPtr fill;
                if (parser.consume(",")) fill = parser.expression();
                parser.finish();
                std::size_t length = 0;
                if (directive == ".RES") {
                    if (amount < 0 || amount > 65536) throw std::invalid_argument(".res size outside 0..65536");
                    length = static_cast<std::size_t>(amount);
                } else {
                    if (amount < 1 || amount > 65536) throw std::invalid_argument(".align boundary outside 1..65536");
                    length = static_cast<std::size_t>((amount - static_cast<int64_t>(_address % amount)) % amount);
                }
                if (!fill) {
                    // Reserve only: no bytes are emitted (holes stay holes).
                    if (_address > _capacity || length > _capacity - _address) throw capacityError();
                    _address += static_cast<unsigned>(length);
                    return;
                }
                row.kind = Row::Kind::Fill;
                row.fill = fill;
                row.length = length;
            } else if (directive == ".INCBIN") {
                const auto name = parser.string();
                if (!name) throw std::invalid_argument(".incbin expects a quoted file name");
                int64_t offset = 0;
                std::optional<int64_t> size;
                if (parser.consume(",")) {
                    offset = requiredPassOne(parser.expression(), ".incbin offset");
                    if (parser.consume(",")) size = requiredPassOne(parser.expression(), ".incbin length");
                }
                parser.finish();
                const fs::path path = line.directory / *name;
                std::ifstream file(path, std::ios::binary);
                if (!file) throw std::invalid_argument("cannot open .incbin file '" + path.string() + "'");
                std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                if (offset < 0 || static_cast<uint64_t>(offset) > bytes.size()) throw std::invalid_argument(".incbin offset beyond end of file");
                bytes.erase(0, static_cast<std::size_t>(offset));
                if (size) {
                    if (*size < 0 || static_cast<uint64_t>(*size) > bytes.size()) throw std::invalid_argument(".incbin length beyond end of file");
                    bytes.resize(static_cast<std::size_t>(*size));
                }
                if (bytes.size() > 65536u) throw std::invalid_argument(".incbin data exceeds 16-bit address space");
                row.kind = Row::Kind::Bytes;
                row.length = bytes.size();
                row.data.push_back({nullptr, std::move(bytes)});
            } else if (directive == ".INCLUDE") {
                throw std::invalid_argument(".include must stand alone on its line");
            } else {
                throw std::invalid_argument("unknown directive '" + directive + "'");
            }
        } else {
            planInstruction(text, row);
        }
        if (_address > _capacity || row.length > _capacity - _address) throw capacityError();
        row.address = static_cast<uint16_t>(_address);
        row.segment = _segment;
        for (std::size_t i = 0; i < row.length; ++i) {
            const auto target = static_cast<uint16_t>(_address + i);
            if (!output().emplace(target, 0).second) {
                throw std::invalid_argument("output overlaps previously emitted address " + std::to_string(target));
            }
        }
        _address += static_cast<unsigned>(row.length);
        _rows.push_back(std::move(row));
    }

    std::invalid_argument capacityError() const {
        if (_segment == chrSegment) return std::invalid_argument("CHR segment exceeds 8 KiB ($0000..1FFF)");
        return std::invalid_argument(_capacity == 2048 ? "program exceeds 2048-byte output" : "output exceeds 16-bit address space");
    }
    std::map<uint16_t, uint8_t> &output() { return segmentBytes(_segment); }
    std::map<uint16_t, uint8_t> &segmentBytes(int segment) {
        if (segment == codeSegment) return _image.bytes;
        if (segment == chrSegment) return _image.chr;
        return _image.banks[static_cast<unsigned>(segment)];
    }

    // Zero page only for operands whose value is known now without labels,
    // i.e. literals and constants defined earlier; a lone 3-4 digit hex
    // literal stays absolute (ASM2). Labels stay absolute as in ASM2.
    bool zeroPageOperand(const ExprPtr &expr) const {
        if (expr->kind == Expr::Kind::Number && expr->hexLiteral) return expr->digits <= 2;
        const auto isLabel = [this](const std::string &n) {
            const auto found = _symbols.find(n);
            return found == _symbols.end() || found->second.label;
        };
        if (referencesLabel(*expr, isLabel)) return false;
        const auto value = evaluate(*expr, [this](const Expr &symbol) { return knownValue(symbol, false); });
        return value && *value >= 0 && *value <= 0xff;
    }

    void planInstruction(std::string_view text, Row &row) {
        const auto end = text.find_first_of(" \t\r");
        const auto mnemonic = normalize(std::string(text.substr(0, end)));
        const Instruction instruction = getInstructionEnum(mnemonic);
        if (instruction == Illegal) throw std::invalid_argument("unknown mnemonic '" + mnemonic + "'");
        const auto operandText = end == std::string_view::npos ? std::string_view{} : trim(text.substr(end));
        Parser parser(tokenize(operandText), _scope);
        MemoryMode mode = Implied;
        std::optional<MemoryMode> fallback;
        if (parser.atEnd()) {
            mode = Implied;
        } else if (normalize(std::string(operandText)) == "A" &&
                   getInfoFromInstructionAndMode(instruction, Accumulator).instruction != Illegal) {
            mode = Accumulator;
        } else if (parser.consume("#")) {
            row.operand = parser.expression();
            parser.finish();
            mode = Immediate;
        } else if (parser.consume("(")) {
            row.operand = parser.expression();
            if (parser.consume(",")) {
                parser.requireRegister('X'); parser.require(")"); parser.finish();
                mode = _IndirectX_;
            } else {
                parser.require(")");
                if (parser.consume(",")) {
                    parser.requireRegister('Y'); parser.finish();
                    mode = _Indirect_Y;
                } else {
                    parser.finish();
                    mode = Indirect;
                }
            }
        } else {
            row.operand = parser.expression();
            const bool zeroPage = zeroPageOperand(row.operand);
            mode = zeroPage ? ZeroPage : Absolute;
            fallback = zeroPage ? std::optional{Absolute} : std::nullopt;
            if (parser.consume(",")) {
                if (parser.consumeRegister('X')) {
                    mode = zeroPage ? ZeroPageX : AbsoluteX;
                    fallback = zeroPage ? std::optional{AbsoluteX} : std::nullopt;
                } else {
                    parser.requireRegister('Y');
                    mode = zeroPage ? ZeroPageY : AbsoluteY;
                    fallback = zeroPage ? std::optional{AbsoluteY} : std::nullopt;
                }
            }
            parser.finish();
            if (branchInstruction(instruction)) {
                if (mode != ZeroPage && mode != Absolute) throw std::invalid_argument("branch cannot have an index register");
                mode = Relative;
                fallback.reset();
            }
        }
        auto info = getInfoFromInstructionAndMode(instruction, mode);
        if (info.instruction == Illegal && fallback) info = getInfoFromInstructionAndMode(instruction, *fallback);
        if (info.instruction == Illegal) throw std::invalid_argument("unsupported addressing mode for " + mnemonic);
        row.kind = Row::Kind::Instruction;
        row.info = info;
        row.length = info.instructionLength;
    }

    void passTwo(const Row &row) {
        std::string bytes;
        switch (row.kind) {
        case Row::Kind::Instruction: {
            int64_t value = row.operand ? passTwoValue(row.operand) : 0;
            const auto mode = row.info.mode;
            if (mode == Relative) {
                wordValue(value, "branch target");
                const auto displacement = relativeBranchByte(row.address, static_cast<uint16_t>(value));
                if (!displacement) throw std::invalid_argument("branch target outside -128..127 displacement range");
                value = *displacement;
            } else if (mode == Immediate) {
                byteValue(value, "immediate value");
            } else if (mode == _IndirectX_) {
                byteValue(value, "indexed-indirect pointer");
            } else if (mode == _Indirect_Y) {
                byteValue(value, "indirect-indexed pointer");
            }
            bytes = emitInstruction(row.info, value);
            break;
        }
        case Row::Kind::Bytes:
        case Row::Kind::Words:
            for (const auto &item : row.data) {
                if (!item.expr) {
                    bytes += item.text;
                    continue;
                }
                const auto value = passTwoValue(item.expr);
                if (row.kind == Row::Kind::Bytes) byteValue(value, ".byte value");
                else wordValue(value, ".word value");
                bytes.push_back(static_cast<char>(value & 0xff));
                if (row.kind == Row::Kind::Words) bytes.push_back(static_cast<char>((value >> 8) & 0xff));
            }
            break;
        case Row::Kind::Fill: {
            const auto value = passTwoValue(row.fill);
            byteValue(value, "fill value");
            bytes.assign(row.length, static_cast<char>(value));
            break;
        }
        }
        if (bytes.size() != row.length) throw std::logic_error("assembler pass length changed");
        auto &target = segmentBytes(row.segment);
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            target.at(static_cast<uint16_t>(row.address + i)) = static_cast<uint8_t>(bytes[i]);
        }
    }

    unsigned _address;
    unsigned _capacity;
    unsigned _codeCapacity;
    static constexpr int codeSegment = -1;
    static constexpr int chrSegment = -2;
    int _segment = codeSegment; // CODE, CHR or bank number.
    std::map<int, unsigned> _segmentAddress; // Saved counters of inactive segments.
    std::string _scope;
    AssemblyImage _image;
    std::vector<Row> _rows;
    std::map<std::string, Symbol> _symbols;
    std::set<std::string> _resolving;
};
} // namespace

std::string translateAssemblyLine(const std::string line) {
    try {
        const auto normalized = normalize(line.substr(0, line.find(';')));
        const auto text = trim(normalized);
        if (text.empty()) return {};
        const auto plan = planLegacyInstruction(text);
        return emitInstruction(plan.info, plan.value);
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(std::string(error.what()) + " in '" + line + "'");
    }
}

AssemblyImage assembleProgram(std::istream &stream, uint16_t origin) {
    return ProgramAssembler(origin, 65536).run(stream, std::nullopt);
}

AssemblyImage assembleProgram(std::istream &stream, uint16_t origin, const std::filesystem::path &sourcePath) {
    return ProgramAssembler(origin, 65536).run(stream, sourcePath);
}

AssemblyImage assembleFile(const std::filesystem::path &path, uint16_t origin) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("could not open input " + path.string());
    return assembleProgram(input, origin, path);
}

AssembledMemoryT assembleCode(std::istream &stream) {
    const auto image = ProgramAssembler(0, 2048).run(stream, std::nullopt);
    AssembledMemoryT memory{};
    for (const auto &[address, value] : image.bytes) memory.at(address) = value;
    return memory;
}
} // namespace matnes
