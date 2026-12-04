#pragma once

#include "machine.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace matnes {
// Versioned savestate file: "MNSS", u16 format version, u32 PRG+CHR CRC32 of
// the cartridge, u8 region, then the machine's tagged sections (see
// Machine::saveState). All integers little endian.
// Versions: 2 DMC (E2); 3 DMC timer in APU cycles; 4 unified DMA; 5 PPU $2007
// read cooldown; 6 PPU latch decay stamps; 7 APU IRQ as seen by the CPU.
inline constexpr uint16_t savestateVersion = 7;
// Oldest format version that still loads (missing fields get defaults).
inline constexpr uint16_t oldestSavestateVersion = 4;

std::string saveMachineState(const Machine &machine);
// Wrong ROM, region, version or malformed data throws StateError and leaves
// the machine exactly as it was.
void loadMachineState(Machine &machine, std::string_view state);

struct SavestateInfo {
    uint16_t version = 0;
    uint32_t romCrc = 0;
    Region region = Region::Ntsc;
    std::string writer;                                    // Informational "INFO" section: matnes version.
    std::vector<std::pair<std::string, uint32_t>> sections; // Tag and byte length.
};
SavestateInfo inspectSavestate(std::string_view state);

// FNV-1a 64 over CPU RAM ($0000-$07FF, side-effect free) and the last
// completed picture's palette indices (NES PPU) or RGB pixels otherwise.
uint64_t machineHash(const Machine &machine);
} // namespace matnes
