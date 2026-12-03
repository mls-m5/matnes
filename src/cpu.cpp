#include "cpu.h"
#include "instruction-mode.h"
#include <functional>
#include <vector>

using namespace matnes::cpu;

void Cpu::tick() {
    if (_extraClockCycles > 0) {
        --_extraClockCycles;
        ++_cycles;
        return;
    }

    uint8_t opCode = ramBig(_programCounter);
    auto instruction = instructionModes[opCode];

    if (instruction.instruction == Instruction::Illegal) {
        throw std::invalid_argument(
            "got invalid opcode " + std::to_string(opCode) +
            " at ram address " + std::to_string(_programCounter));
    }
    if (instruction.instructionLength > 1) {
        src(ramBig(wrapAddress(int{_programCounter} + 1)));
    }
    if (instruction.instructionLength > 2) {
        src2(ramBig(wrapAddress(int{_programCounter} + 2)));
    }
    _programCounter = wrapAddress(int{_programCounter} + instruction.instructionLength);

    // Official base costs are 2..7, and this tick counts as the first cycle.
    _extraClockCycles = static_cast<uint8_t>(instruction.executionTime - 1u);

    auto memory = (this->*instruction.memoryFunction)();
    if (instruction.extraPagingTime && pageCrossed()) {
        ++_extraClockCycles;
    }
    (this->*instruction.instructionFunction)(memory);
    ++_cycles;
}
