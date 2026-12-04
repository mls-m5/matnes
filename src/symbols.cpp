#include "symbols.h"

#include <charconv>
#include <iomanip>
#include <istream>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace matnes {
namespace {
std::string upperCase(std::string_view text) {
    std::string out(text);
    for (auto &c : out) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return out;
}
void line(std::ostringstream &out, uint16_t address, const std::string &name) {
    out << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << address << ' ' << name << '\n';
}
} // namespace

std::string formatSymbols(const AssemblyImage &image) {
    std::multimap<uint16_t, std::string> byAddress;
    for (const auto &[name, address] : image.labels) byAddress.emplace(address, name);
    std::ostringstream out;
    for (const auto &[address, name] : byAddress) line(out, address, name);
    std::multimap<uint16_t, std::string> constants;
    for (const auto &[name, value] : image.constants) {
        if (value >= 0 && value <= 0xffff) constants.emplace(static_cast<uint16_t>(value), name);
    }
    for (const auto &[address, name] : constants) line(out, address, name);
    return out.str();
}

SymbolTable SymbolTable::parse(std::istream &input) {
    SymbolTable table;
    std::size_t number = 0;
    for (std::string text; std::getline(input, text);) {
        ++number;
        const auto comment = text.find(';');
        if (comment != std::string::npos) text.resize(comment);
        std::istringstream fields(text);
        std::string address;
        std::string name;
        if (!(fields >> address)) continue;
        std::string extra;
        if (!(fields >> name) || (fields >> extra)) {
            throw std::invalid_argument("symbol file line " + std::to_string(number) + ": expected 'ADDR NAME'");
        }
        unsigned value = 0;
        const auto parsed = std::from_chars(address.data(), address.data() + address.size(), value, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != address.data() + address.size() || value > 0xffff) {
            throw std::invalid_argument("symbol file line " + std::to_string(number) + ": bad address '" + address + "'");
        }
        table.add(static_cast<uint16_t>(value), name);
    }
    return table;
}

void SymbolTable::add(uint16_t address, std::string name) {
    name = upperCase(name);
    _byAddress.emplace(address, name); // Keeps the first name per address.
    _byName.emplace(std::move(name), address);
}

std::optional<uint16_t> SymbolTable::find(std::string_view name) const {
    const auto found = _byName.find(upperCase(name));
    if (found == _byName.end()) return std::nullopt;
    return found->second;
}

std::optional<std::string> SymbolTable::nameAt(uint16_t address) const {
    const auto found = _byAddress.find(address);
    if (found == _byAddress.end()) return std::nullopt;
    return found->second;
}

std::optional<uint16_t> parseAddress(std::string_view text, const SymbolTable &symbols) {
    std::string_view digits = text;
    if (digits.starts_with("$")) digits.remove_prefix(1);
    else if (digits.starts_with("0x") || digits.starts_with("0X")) digits.remove_prefix(2);
    unsigned value = 0;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
    if (!digits.empty() && parsed.ec == std::errc{} && parsed.ptr == digits.data() + digits.size() && value <= 0xffff) {
        // A bare word like "BEEF" could be a label too: a symbol wins if defined.
        if (digits.size() == text.size()) {
            if (const auto symbol = symbols.find(text)) return symbol;
        }
        return static_cast<uint16_t>(value);
    }
    return symbols.find(text);
}
} // namespace matnes
