#pragma once

#include <ostream>
#include <string>
#include <vector>

namespace matnes::graphics {
// matnes-check sprites --rom R --play REC.mnr --out DIR [--frames N] [--sprite-limit on|off]
int runSpritesCommand(const std::vector<std::string> &args, std::ostream &out, std::ostream &err);
// matnes-check map --rom R --play REC.mnr --out FILE.png [--frames N] [--keep first|last]
//     [--min-pictures N]: one FILE-NNN.png per connected section, FILE.json lists them.
int runMapCommand(const std::vector<std::string> &args, std::ostream &out, std::ostream &err);
} // namespace matnes::graphics
