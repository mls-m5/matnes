#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <istream>
#include <map>
#include <optional>
#include <string>

namespace matnes {

using AssembledMemoryT = std::array<uint8_t, 1024 * 2>;

//! Assemble one numeric instruction, returning raw bytes (including zeroes).
//! Blank/comment-only lines produce no bytes. Invalid syntax/mnemonic/mode/value
//! throws std::invalid_argument. Labels/directives require assembleProgram().
//! This originless compatibility API keeps branch operands as raw bytes.
std::string translateAssemblyLine(const std::string line);

// Sparse 16-bit CPU image: only explicitly emitted addresses are present.
// Labels are case-insensitive and returned with uppercase names.
struct AssemblyImage {
    std::map<uint16_t, uint8_t> bytes;
    // Labels, local ones qualified as GLOBAL@LOCAL (or @LOCAL before any global).
    std::map<std::string, uint16_t> labels;
    // `NAME = expression` constants after full resolution.
    std::map<std::string, int64_t> constants;
    // Bytes emitted after `.segment "CHR"`: a separate 8 KiB address space
    // $0000..1FFF for CHR-ROM (ASM5). Empty when the program has none.
    std::map<uint16_t, uint8_t> chr;
    // `.segment "BANKn"`: switchable 8 KiB PRG banks for mapper layouts such
    // as FME-7, keyed by bank number, each by CPU address ($8000..DFFF).
    std::map<unsigned, std::map<uint16_t, uint8_t>> banks;
};

// Branch operands in the two-pass API are target addresses. Compute the
// displacement from the wrapped PC after the instruction, without truncation.
constexpr std::optional<uint8_t> relativeBranchByte(uint16_t instructionAddress, uint16_t target) {
    const auto next = (static_cast<unsigned>(instructionAddress) + 2u) & 0xffffu;
    int displacement = static_cast<int>(target) - static_cast<int>(next);
    if (displacement > 32767) displacement -= 65536;
    if (displacement < -32768) displacement += 65536;
    if (displacement < -128 || displacement > 127) return std::nullopt;
    return static_cast<uint8_t>(static_cast<unsigned>(displacement) & 0xffu);
}

//! Two passes with labels, comments, .org, .byte, .word and target branches.
//! No iNES format or file output is implied. Rejects overlap and address overflow.
//! ASM4 adds decimal/binary/char literals, `NAME = expr` constants, expressions
//! (+ - * / & | ^ << >>, parentheses, unary - < >), local @labels, .res, .align,
//! .ascii, .include and .incbin (see docs/assembler.md). Without a source path,
//! .include/.incbin resolve relative to the current directory.
AssemblyImage assembleProgram(std::istream &stream, uint16_t origin = 0);
//! Same, with `sourcePath` naming the stream for diagnostics and as the base
//! directory for .include/.incbin.
AssemblyImage assembleProgram(std::istream &stream, uint16_t origin, const std::filesystem::path &sourcePath);
AssemblyImage assembleFile(const std::filesystem::path &path, uint16_t origin = 0);

//! Two-pass assembly into zero-initialized 2 KiB RAM, origin 0. Reports source
//! lines and rejects output outside the array. Unlike the originless single-line
//! API, branch operands here are target addresses, not raw displacement bytes.
AssembledMemoryT assembleCode(std::istream &stream);

} // namespace matnes
