#pragma once

#include "cpu.h"
#include "execution-times.h"
#include "instruction-lookup.h"
#include "instructions.h"
#include <iterator>

namespace matnes {
namespace cpu {

enum class ConditionalCycles { None, PageCross, BranchTakenAndPageCross };

// Cycle counts of unofficial opcodes (nesdev "CPU unofficial opcodes"): they
// follow the official read, write or read-modify-write shapes of their mode.
// Negative: one more cycle when indexing crosses a page.
constexpr int unofficialExecutionTime(Instruction instruction, MemoryMode mode) {
    const bool modify = instruction == SLO || instruction == RLA || instruction == SRE || instruction == RRA ||
                        instruction == DCP || instruction == ISB;
    const bool write = instruction == SAX || instruction == SHA || instruction == SHX || instruction == SHY ||
                       instruction == TAS;
    switch (mode) {
    case Immediate: case Implied: return 2;
    case ZeroPage: return modify ? 5 : 3;
    case ZeroPageX: case ZeroPageY: return modify ? 6 : 4;
    case Absolute: return modify ? 6 : 4;
    case AbsoluteX: case AbsoluteY: return modify ? 7 : (write ? 5 : -4);
    case _IndirectX_: return modify ? 8 : 6;
    case _Indirect_Y: return modify ? 8 : (write ? 6 : -5);
    default: return 0;
    }
}

struct InstructionInfo {
    typedef decltype(&Cpu::accumculator) MemoryFunctionType;
    typedef decltype(&Cpu::ADC) InstructionFunctionType;

    constexpr MemoryFunctionType getMemoryFunction(MemoryMode mode) {
        switch (mode) {
        case Accumulator:
            return &Cpu::accumculator;
        case Immediate:
            return &Cpu::immediate;
        case ZeroPage:
            return &Cpu::zeroPage;
        case ZeroPageX:
            return &Cpu::zeroPageX;
        case ZeroPageY:
            return &Cpu::zeroPageY;
        case Absolute:
            return &Cpu::absolute;
        case AbsoluteX:
            return &Cpu::absoluteX;
        case AbsoluteY:
            return &Cpu::absoluteY;
        case Implied:
            return &Cpu::implied;
        case Relative:
            return &Cpu::relative;
        case _IndirectX_:
            return &Cpu::indirectX;
        case _Indirect_Y:
            return &Cpu::indirectY;
        case AbsoluteIndirect:
            return &Cpu::absoluteIndirect;
        case Indirect: // JMP (absolute)
            return &Cpu::absoluteIndirect;
        }

        return nullptr;
    }

    constexpr uint8_t getInstructionLength(MemoryMode mode) {
        switch (mode) {
        case Absolute:
        case AbsoluteX:
        case AbsoluteY:
        case Indirect:
        case AbsoluteIndirect:
            return 3;
        case Accumulator:
        case Implied:
            return 1;
        default:
            return 2;
        }
    }

    constexpr InstructionInfo(uint8_t opCode,
                              Instruction instruction = Illegal,
                              MemoryMode mode = Implied,
                              bool isOfficial = true)
        : instruction(instruction), mode(mode), official(isOfficial && instruction != Illegal), opCode(opCode) {
        if (instruction != Illegal) {
            const int cycles = isOfficial ? getExecutionTime(instruction, mode) : unofficialExecutionTime(instruction, mode);
            conditionalCycles = mode == Relative
                ? ConditionalCycles::BranchTakenAndPageCross
                : (cycles < 0 ? ConditionalCycles::PageCross : ConditionalCycles::None);
            extraPagingTime = conditionalCycles == ConditionalCycles::PageCross;
            // The timing table contains small signed cycle counts; the sign
            // encodes a conditional cost, not part of the base cycle count.
            executionTime = static_cast<uint8_t>(cycles < 0 ? -cycles : cycles);
            instructionLength = getInstructionLength(mode);
            memoryFunction = getMemoryFunction(mode);
            instructionFunction = getInstructionFunction(instruction);
        }
    }

    constexpr InstructionInfo() = default;
    constexpr InstructionInfo(const InstructionInfo &) = default;
    constexpr InstructionInfo &operator=(const InstructionInfo &) = default;

    Instruction instruction = Illegal;
    MemoryMode mode = Implied;
    bool official = false; // Documented opcode; unofficial ones are CPU-only.
    ConditionalCycles conditionalCycles = ConditionalCycles::None;
    bool extraPagingTime = false;
    uint8_t opCode = 0;
    uint8_t executionTime = 0;
    uint8_t instructionLength = 0;
    MemoryFunctionType memoryFunction = nullptr;
    InstructionFunctionType instructionFunction = nullptr;
};

constexpr InstructionInfo instructionModes[] = {
    {0x0, BRK},
    {0x1, ORA, _IndirectX_},
    {0x2}, // unused
    {0x3, SLO, _IndirectX_, false}, // unofficial
    {0x4, NOP, ZeroPage, false}, // unofficial
    {0x5, ORA, ZeroPage},
    {0x6, ASL, ZeroPage},
    {0x7, SLO, ZeroPage, false}, // unofficial
    {0x8, PHP},
    {0x9, ORA, Immediate},
    {0xA, ASL, Accumulator},
    {0xB, ANC, Immediate, false}, // unofficial
    {0xC, NOP, Absolute, false}, // unofficial
    {0xD, ORA, Absolute},
    {0xE, ASL, Absolute},
    {0xF, SLO, Absolute, false}, // unofficial
    {0x10, BPL, Relative},
    {0x11, ORA, _Indirect_Y},
    {0x12}, // unused
    {0x13, SLO, _Indirect_Y, false}, // unofficial
    {0x14, NOP, ZeroPageX, false}, // unofficial
    {0x15, ORA, ZeroPageX},
    {0x16, ASL, ZeroPageX},
    {0x17, SLO, ZeroPageX, false}, // unofficial
    {0x18, CLC},
    {0x19, ORA, AbsoluteY},
    {0x1A, NOP, Implied, false}, // unofficial
    {0x1B, SLO, AbsoluteY, false}, // unofficial
    {0x1C, NOP, AbsoluteX, false}, // unofficial
    {0x1D, ORA, AbsoluteX},
    {0x1E, ASL, AbsoluteX},
    {0x1F, SLO, AbsoluteX, false}, // unofficial
    {0x20, JSR, Absolute},
    {0x21, AND, _IndirectX_},
    {0x22}, // unused
    {0x23, RLA, _IndirectX_, false}, // unofficial
    {0x24, BIT, ZeroPage},
    {0x25, AND, ZeroPage},
    {0x26, ROL, ZeroPage},
    {0x27, RLA, ZeroPage, false}, // unofficial
    {0x28, PLP},
    {0x29, AND, Immediate},
    {0x2A, ROL, Accumulator},
    {0x2B, ANC, Immediate, false}, // unofficial
    {0x2C, BIT, Absolute},
    {0x2D, AND, Absolute},
    {0x2E, ROL, Absolute},
    {0x2F, RLA, Absolute, false}, // unofficial
    {0x30, BMI, Relative},
    {0x31, AND, _Indirect_Y},
    {0x32}, // unused
    {0x33, RLA, _Indirect_Y, false}, // unofficial
    {0x34, NOP, ZeroPageX, false}, // unofficial
    {0x35, AND, ZeroPageX},
    {0x36, ROL, ZeroPageX},
    {0x37, RLA, ZeroPageX, false}, // unofficial
    {0x38, SEC},
    {0x39, AND, AbsoluteY},
    {0x3A, NOP, Implied, false}, // unofficial
    {0x3B, RLA, AbsoluteY, false}, // unofficial
    {0x3C, NOP, AbsoluteX, false}, // unofficial
    {0x3D, AND, AbsoluteX},
    {0x3E, ROL, AbsoluteX},
    {0x3F, RLA, AbsoluteX, false}, // unofficial
    {0x40, RTI},
    {0x41, EOR, _IndirectX_},
    {0x42}, // unused
    {0x43, SRE, _IndirectX_, false}, // unofficial
    {0x44, NOP, ZeroPage, false}, // unofficial
    {0x45, EOR, ZeroPage},
    {0x46, LSR, ZeroPage},
    {0x47, SRE, ZeroPage, false}, // unofficial
    {0x48, PHA},
    {0x49, EOR, Immediate},
    {0x4A, LSR, Accumulator},
    {0x4B, ALR, Immediate, false}, // unofficial
    {0x4C, JMP, Absolute},
    {0x4D, EOR, Absolute},
    {0x4E, LSR, Absolute},
    {0x4F, SRE, Absolute, false}, // unofficial
    {0x50, BVC, Relative},
    {0x51, EOR, _Indirect_Y},
    {0x52}, // unused
    {0x53, SRE, _Indirect_Y, false}, // unofficial
    {0x54, NOP, ZeroPageX, false}, // unofficial
    {0x55, EOR, ZeroPageX},
    {0x56, LSR, ZeroPageX},
    {0x57, SRE, ZeroPageX, false}, // unofficial
    {0x58, CLI},
    {0x59, EOR, AbsoluteY},
    {0x5A, NOP, Implied, false}, // unofficial
    {0x5B, SRE, AbsoluteY, false}, // unofficial
    {0x5C, NOP, AbsoluteX, false}, // unofficial
    {0x5D, EOR, AbsoluteX},
    {0x5E, LSR, AbsoluteX},
    {0x5F, SRE, AbsoluteX, false}, // unofficial
    {0x60, RTS},
    {0x61, ADC, _IndirectX_},
    {0x62}, // unused
    {0x63, RRA, _IndirectX_, false}, // unofficial
    {0x64, NOP, ZeroPage, false}, // unofficial
    {0x65, ADC, ZeroPage},
    {0x66, ROR, ZeroPage},
    {0x67, RRA, ZeroPage, false}, // unofficial
    {0x68, PLA},
    {0x69, ADC, Immediate},
    {0x6A, ROR, Accumulator},
    {0x6B, ARR, Immediate, false}, // unofficial
    {0x6C, JMP, Indirect},
    {0x6D, ADC, Absolute},
    {0x6E, ROR, Absolute},
    {0x6F, RRA, Absolute, false}, // unofficial
    {0x70, BVS, Relative},
    {0x71, ADC, _Indirect_Y},
    {0x72}, // unused
    {0x73, RRA, _Indirect_Y, false}, // unofficial
    {0x74, NOP, ZeroPageX, false}, // unofficial
    {0x75, ADC, ZeroPageX},
    {0x76, ROR, ZeroPageX},
    {0x77, RRA, ZeroPageX, false}, // unofficial
    {0x78, SEI},
    {0x79, ADC, AbsoluteY},
    {0x7A, NOP, Implied, false}, // unofficial
    {0x7B, RRA, AbsoluteY, false}, // unofficial
    {0x7C, NOP, AbsoluteX, false}, // unofficial
    {0x7D, ADC, AbsoluteX},
    {0x7E, ROR, AbsoluteX},
    {0x7F, RRA, AbsoluteX, false}, // unofficial
    {0x80, NOP, Immediate, false}, // unofficial
    {0x81, STA, _IndirectX_},
    {0x82, NOP, Immediate, false}, // unofficial
    {0x83, SAX, _IndirectX_, false}, // unofficial
    {0x84, STY, ZeroPage},
    {0x85, STA, ZeroPage},
    {0x86, STX, ZeroPage},
    {0x87, SAX, ZeroPage, false}, // unofficial
    {0x88, DEY},
    {0x89, NOP, Immediate, false}, // unofficial
    {0x8A, TXA},
    {0x8B, ANE, Immediate, false}, // unofficial
    {0x8C, STY, Absolute},
    {0x8D, STA, Absolute},
    {0x8E, STX, Absolute},
    {0x8F, SAX, Absolute, false}, // unofficial
    {0x90, BCC, Relative},
    {0x91, STA, _Indirect_Y},
    {0x92}, // unused
    {0x93, SHA, _Indirect_Y, false}, // unofficial
    {0x94, STY, ZeroPageX},
    {0x95, STA, ZeroPageX},
    {0x96, STX, ZeroPageY},
    {0x97, SAX, ZeroPageY, false}, // unofficial
    {0x98, TYA},
    {0x99, STA, AbsoluteY},
    {0x9A, TXS},
    {0x9B, TAS, AbsoluteY, false}, // unofficial
    {0x9C, SHY, AbsoluteX, false}, // unofficial
    {0x9D, STA, AbsoluteX},
    {0x9E, SHX, AbsoluteY, false}, // unofficial
    {0x9F, SHA, AbsoluteY, false}, // unofficial
    {0xA0, LDY, Immediate},
    {0xA1, LDA, _IndirectX_},
    {0xA2, LDX, Immediate},
    {0xA3, LAX, _IndirectX_, false}, // unofficial
    {0xA4, LDY, ZeroPage},
    {0xA5, LDA, ZeroPage},
    {0xA6, LDX, ZeroPage},
    {0xA7, LAX, ZeroPage, false}, // unofficial
    {0xA8, TAY},
    {0xA9, LDA, Immediate},
    {0xAA, TAX},
    {0xAB, LXA, Immediate, false}, // unofficial
    {0xAC, LDY, Absolute},
    {0xAD, LDA, Absolute},
    {0xAE, LDX, Absolute},
    {0xAF, LAX, Absolute, false}, // unofficial
    {0xB0, BCS, Relative},
    {0xB1, LDA, _Indirect_Y},
    {0xB2}, // unused
    {0xB3, LAX, _Indirect_Y, false}, // unofficial
    {0xB4, LDY, ZeroPageX},
    {0xB5, LDA, ZeroPageX},
    {0xB6, LDX, ZeroPageY},
    {0xB7, LAX, ZeroPageY, false}, // unofficial
    {0xB8, CLV},
    {0xB9, LDA, AbsoluteY},
    {0xBA, TSX},
    {0xBB, LAS, AbsoluteY, false}, // unofficial
    {0xBC, LDY, AbsoluteX},
    {0xBD, LDA, AbsoluteX},
    {0xBE, LDX, AbsoluteY},
    {0xBF, LAX, AbsoluteY, false}, // unofficial
    {0xC0, CPY, Immediate},
    {0xC1, CMP, _IndirectX_},
    {0xC2, NOP, Immediate, false}, // unofficial
    {0xC3, DCP, _IndirectX_, false}, // unofficial
    {0xC4, CPY, ZeroPage},
    {0xC5, CMP, ZeroPage},
    {0xC6, DEC, ZeroPage},
    {0xC7, DCP, ZeroPage, false}, // unofficial
    {0xC8, INY},
    {0xC9, CMP, Immediate},
    {0xCA, DEX},
    {0xCB, SBX, Immediate, false}, // unofficial
    {0xCC, CPY, Absolute},
    {0xCD, CMP, Absolute},
    {0xCE, DEC, Absolute},
    {0xCF, DCP, Absolute, false}, // unofficial
    {0xD0, BNE, Relative},
    {0xD1, CMP, _Indirect_Y},
    {0xD2}, // unused
    {0xD3, DCP, _Indirect_Y, false}, // unofficial
    {0xD4, NOP, ZeroPageX, false}, // unofficial
    {0xD5, CMP, ZeroPageX},
    {0xD6, DEC, ZeroPageX},
    {0xD7, DCP, ZeroPageX, false}, // unofficial
    {0xD8, CLD},
    {0xD9, CMP, AbsoluteY},
    {0xDA, NOP, Implied, false}, // unofficial
    {0xDB, DCP, AbsoluteY, false}, // unofficial
    {0xDC, NOP, AbsoluteX, false}, // unofficial
    {0xDD, CMP, AbsoluteX},
    {0xDE, DEC, AbsoluteX},
    {0xDF, DCP, AbsoluteX, false}, // unofficial
    {0xE0, CPX, Immediate},
    {0xE1, SBC, _IndirectX_},
    {0xE2, NOP, Immediate, false}, // unofficial
    {0xE3, ISB, _IndirectX_, false}, // unofficial
    {0xE4, CPX, ZeroPage},
    {0xE5, SBC, ZeroPage},
    {0xE6, INC, ZeroPage},
    {0xE7, ISB, ZeroPage, false}, // unofficial
    {0xE8, INX},
    {0xE9, SBC, Immediate},
    {0xEA, NOP},
    {0xEB, SBC, Immediate, false}, // unofficial
    {0xEC, CPX, Absolute},
    {0xED, SBC, Absolute},
    {0xEE, INC, Absolute},
    {0xEF, ISB, Absolute, false}, // unofficial
    {0xF0, BEQ, Relative},
    {0xF1, SBC, _Indirect_Y},
    {0xF2}, // unused
    {0xF3, ISB, _Indirect_Y, false}, // unofficial
    {0xF4, NOP, ZeroPageX, false}, // unofficial
    {0xF5, SBC, ZeroPageX},
    {0xF6, INC, ZeroPageX},
    {0xF7, ISB, ZeroPageX, false}, // unofficial
    {0xF8, SED},
    {0xF9, SBC, AbsoluteY},
    {0xFA, NOP, Implied, false}, // unofficial
    {0xFB, ISB, AbsoluteY, false}, // unofficial
    {0xFC, NOP, AbsoluteX, false}, // unofficial
    {0xFD, SBC, AbsoluteX},
    {0xFE, INC, AbsoluteX},
    {0xFF, ISB, AbsoluteX, false}, // unofficial
};

constexpr InstructionInfo getInfoFromInstructionAndMode(Instruction instruction,
                                                        MemoryMode mode) {
    if (instruction == Illegal) return {};
    for (size_t index = 0; index < std::size(instructionModes); ++index) {
        auto &instructionInfo = instructionModes[index];
        if (instructionInfo.official && instructionInfo.instruction == instruction &&
            instructionInfo.mode == mode) {
            return instructionInfo;
        }
    }
    return {};
}

} // namespace cpu
} // namespace matnes
