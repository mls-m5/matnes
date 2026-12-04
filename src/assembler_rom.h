#pragma once

#include "assembler.h"
#include "loadnes.h"
#include <optional>
#include <string>

namespace matnes {
inline constexpr uint16_t nromAssemblyStart = 0xc000;
constexpr std::optional<std::size_t> nromAssemblyOffset(uint16_t address) {
    if (address < nromAssemblyStart) return std::nullopt;
    return static_cast<std::size_t>(address - nromAssemblyStart);
}

// ASM5 layouts: NROM-128 (16 KiB PRG at $C000) or NROM-256 (32 KiB at $8000),
// with 8 KiB CHR-ROM from the program's CHR segment or a .chr file, otherwise
// CHR-RAM. Gaps in PRG are $FF, gaps in CHR-ROM $00.
struct NromLayout {
    unsigned prgKiB = 16;                 // 16 or 32.
    bool verticalMirroring = false;       // iNES flags 6 bit 0.
    std::optional<std::string> chrData;   // Contents of a --chr file (<= 8 KiB).
};
constexpr uint16_t nromPrgStart(const NromLayout &layout) { return layout.prgKiB == 32 ? 0x8000 : 0xc000; }
cartrige::RomData buildNrom(const AssemblyImage &image, const NromLayout &layout);

// Fixed ASM3 profile: mapper 0, 16 KiB PRG at C000..FFFF, CHR-RAM (CHR-ROM
// only if the program has a CHR segment). Same as buildNrom(image, {}).
// All six vector bytes must be explicit, targeting emitted bytes before FFFA.
// Gaps are filled with FF. This validates/builds data only, without file I/O.
cartrige::RomData buildNromAssembly(const AssemblyImage &image);
cartrige::RomData assembleNrom(std::istream &input);
} // namespace matnes
