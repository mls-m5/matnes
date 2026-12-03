#pragma once

#include "nrom.h"
#include <istream>
#include <string>
#include <vector>

namespace matnes::diagnostics {
enum class Outcome { Pass, Fail, Timeout };
struct Result {
    Outcome outcome = Outcome::Fail;
    uint64_t cycles = 0;
    uint64_t instructions = 0;
    unsigned resets = 0;
    std::string message;
    std::string text;
    std::vector<std::string> history;
};

// Standard nestest log: PC, opcode, A/X/Y/P/SP, and decimal CYC. PPU and
// disassembly columns are deliberately ignored, not used as an oracle.
cpu::Cpu::InstructionTrace parseReferenceLine(const std::string &line);
Result compareNestest(NromMachine &machine, std::istream &reference, uint64_t maxCycles);

inline constexpr uint64_t blarggResetDelay = 178978; // ceil(0.1 * NTSC CPU Hz).
enum class Action { Wait, Pass, Fail, Reset };
class BlarggProtocol {
public:
    constexpr Action observe(bool signature, uint8_t status, uint64_t cycle) {
        if (!signature) return Action::Wait;
        _seenSignature = true;
        if (status != 0x81) { _resetWaiting = false; _resetSent = false; }
        if (status == 0x80) return Action::Wait;
        if (status == 0x81) {
            if (!_resetWaiting && !_resetSent) {
                _resetWaiting = true;
                _resetCycle = cycle;
            }
            if (_resetWaiting && cycle - _resetCycle >= blarggResetDelay) {
                _resetWaiting = false;
                _resetSent = true;
                return Action::Reset;
            }
            return Action::Wait;
        }
        return status == 0 ? Action::Pass : Action::Fail;
    }
    constexpr bool seenSignature() const { return _seenSignature; }
private:
    bool _seenSignature = false;
    bool _resetWaiting = false;
    bool _resetSent = false;
    uint64_t _resetCycle = 0;
};
Result runBlargg(NromMachine &machine, uint64_t maxCycles);
} // namespace matnes::diagnostics
