#pragma once

#include "assembler.h"
#include <cstdint>
#include <iosfwd>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace matnes {
// Symbol files written by `matnes-asm --symbols` and read by `matnes-check run`.
// One `ADDR NAME` per line, ADDR as four uppercase hex digits. Labels come
// first, then constants whose value fits 0..$FFFF (others are left out).
std::string formatSymbols(const AssemblyImage &image);

class SymbolTable {
public:
    // Accepts the format above; blank lines and `;` comments are ignored.
    static SymbolTable parse(std::istream &input);
    void add(uint16_t address, std::string name);
    // Case-insensitive lookup of a name as written in the source.
    std::optional<uint16_t> find(std::string_view name) const;
    // First name recorded for an address (labels before constants).
    std::optional<std::string> nameAt(uint16_t address) const;
    bool empty() const { return _byName.empty(); }
private:
    std::map<std::string, uint16_t> _byName;
    std::map<uint16_t, std::string> _byAddress;
};

// `$C123`, `C123`, `0xC123` or a symbol name (needs `symbols`).
std::optional<uint16_t> parseAddress(std::string_view text, const SymbolTable &symbols);
} // namespace matnes
