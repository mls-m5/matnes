#pragma once

#include "assembler.h"
#include "loadnes.h"

namespace matnes {
inline constexpr uint16_t nromAssemblyStart = 0xc000;
constexpr std::optional<std::size_t> nromAssemblyOffset(uint16_t address) {
    if (address < nromAssemblyStart) return std::nullopt;
    return static_cast<std::size_t>(address - nromAssemblyStart);
}

// Fixed ASM3 profile: mapper 0, 16 KiB PRG at C000..FFFF, CHR-RAM.
// All six vector bytes must be explicit, targeting emitted bytes before FFFA.
// Gaps are filled with FF. This validates/builds data only, without file I/O.
cartrige::RomData buildNromAssembly(const AssemblyImage &image);
cartrige::RomData assembleNrom(std::istream &input);
} // namespace matnes
