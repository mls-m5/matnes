#pragma once

#include "machine.h"

#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

// ST3 command-line tools around ST1 savestates:
//   matnes-check state save --rom R --frames N --out S.mnss [--region ntsc|pal]
//   matnes-check state load --rom R --state S.mnss [--frames N] [--ppm OUT.ppm]
//   matnes-check state info --state S.mnss
//   matnes-check state diff --rom R --state A.mnss --state B.mnss
//   matnes-check state dump --rom R --state S.mnss --dir DIR
namespace matnes::statetools {
int run(const std::vector<std::string> &args, std::ostream &out, std::ostream &err);

// Readable differences between two machines on the same ROM: CPU, RAM,
// PRG-RAM ($6000-7FFF as mapped), PPU registers, palette, OAM, CIRAM and
// mapper state. At most `limit` lines per area.
std::string diffMachines(const Machine &a, const Machine &b, std::size_t limit = 64);

// Raw .bin dumps per area: ram, prg-ram (if $6000-7FFF is readable), vram
// (CIRAM), oam, palette and chr-ram (only for CHR-RAM boards, as mapped).
// Returns the files written.
std::vector<std::filesystem::path> dumpAreas(const Machine &machine, const std::filesystem::path &directory);
} // namespace matnes::statetools
