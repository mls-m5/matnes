#pragma once

#include <array>
#include <cstdint>
#include <istream>
#include <string>

namespace matnes {

using AssembledMemoryT = std::array<uint8_t, 1024 * 2>;

//! Assemble one numeric instruction, returning raw bytes (including zeroes).
//! Whitespace-only lines produce no bytes. Invalid syntax/mnemonic/mode/value
//! throws std::invalid_argument; labels, comments and directives are not yet supported.
std::string translateAssemblyLine(const std::string line);

//! Assemble sequentially into zero-initialized 2 KiB RAM. Reports source line
//! numbers for assembly errors and rejects overflow rather than truncating.
AssembledMemoryT assembleCode(std::istream &stream);

} // namespace matnes
