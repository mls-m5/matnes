#include "cpu.h"
#include "instruction-mode.h"

using namespace matnes::cpu;

namespace {
enum class Access { Read, Write, Modify };
constexpr Access accessFor(Instruction instruction) {
    switch (instruction) {
    case STA: case STX: case STY: case SAX: case SHA: case SHX: case SHY: case TAS: return Access::Write;
    case ASL: case LSR: case ROL: case ROR: case INC: case DEC:
    case SLO: case RLA: case SRE: case RRA: case DCP: case ISB: return Access::Modify;
    default: return Access::Read;
    }
}
}

void Cpu::start() {
    // Cold power-up's three reset stack reads leave S=$FD. Warm reset does
    // not reinitialize S, registers, RAM, or the monotonic cycle counter.
    beginColdStart();
    for (unsigned cycle = 0; cycle < 7; ++cycle) tick();
}

uint8_t Cpu::fetchByte() {
    const uint8_t value = ramBig(_programCounter);
    _programCounter = wrapAddress(int{_programCounter} + 1);
    return value;
}

void Cpu::pollInterrupts(bool masked) {
    _irqPending = _irqPending || (_irqSample && !masked);
    _nmiAccepted = _nmiAccepted || _nmiSample;
}

void Cpu::finishInstruction() {
    // CLI/SEI/PLP change I after the instruction's interrupt poll. RTI has
    // restored I two cycles before its poll and therefore has no such delay.
    const bool masked = (_opcode == 0x58 || _opcode == 0x78 || _opcode == 0x28)
        ? _oldIrqMask : disableInterupts();
    // Branches poll at their operand cycle and (if crossing) fixup cycle.
    // BRK and hardware interrupt/reset sequences do not poll at all.
    if (instructionModes[_opcode].mode != Relative && _opcode != 0x00) {
        pollInterrupts(masked);
    }
    if (_opcode == 0x00) _interruptInhibitOnce = true;
    _step = 0;
}

void Cpu::tick() {
    // Inputs presented between ticks represent the preceding cycle's sampled
    // line state. Bus callbacks during this tick cannot affect its poll.
    _irqSample = _irqLine;
    _nmiSample = _nmiPending;
    if (_sequence != Sequence::None) {
        clockSequence();
    } else if (_step != 0) {
        clockInstruction();
    } else if (_resetPending || (!_interruptInhibitOnce && (_nmiAccepted || _irqPending))) {
        if (_resetPending) {
            _resetPending = false;
            _sequence = Sequence::Reset;
        } else if (_nmiAccepted) {
            _nmiPending = false;
            _nmiAccepted = false;
            _sequence = Sequence::Nmi;
        } else {
            _sequence = Sequence::Irq;
        }
        _irqPending = false;
        _nmiVector = _sequence == Sequence::Nmi;
        clockSequence();
    } else {
        _interruptInhibitOnce = false;
        _nmiVector = false;
        // Every instruction starts with exactly one opcode fetch. No operand,
        // effective-address read, or instruction effect is performed here.
        const uint16_t pc = _programCounter;
        _opcode = ramBig(pc);
        if (instructionModes[_opcode].instruction == Illegal) {
            throw std::invalid_argument("got invalid opcode " + std::to_string(_opcode) +
                                        " at ram address " + std::to_string(pc));
        }
        _programCounter = wrapAddress(int{pc} + 1);
        _oldIrqMask = disableInterupts();
        _step = 1;
    }
    ++_cycles;
}

void Cpu::clockSequence() {
    const bool reset = _sequence == Sequence::Reset;
    const uint16_t vector = reset ? 0xfffc : (_nmiVector ? 0xfffa : 0xfffe);
    switch (_step) {
    case 0: case 1:
        (void)ramBig(PC());
        break;
    case 2: case 3: case 4:
        if (_step == 4 && !reset && !_nmiVector && _nmiSample) {
            _nmiVector = true; // NMI hijacks IRQ before the status push.
            _nmiPending = false;
            _nmiAccepted = false;
        }
        if (reset) {
            (void)ramBig(stackAddress(S()));
            S(wrapByte(unsigned{S()} + 0xffu));
        } else if (_step == 2) {
            push(getHigh(PC()));
        } else if (_step == 3) {
            push(getLow(PC()));
        } else {
            push(static_cast<uint8_t>((status() | 0x20u) & 0xefu));
        }
        break;
    case 5:
        _low = ramBig(vector);
        disableInterupts(true);
        break;
    case 6:
        PC(merge(_low, ramBig(static_cast<uint16_t>(vector + 1u))));
        _interruptInhibitOnce = true;
        _sequence = Sequence::None;
        _step = 0;
        return;
    default: throw std::logic_error("invalid interrupt microstep");
    }
    ++_step;
}

void Cpu::clockInstruction() {
    const auto &info = instructionModes[_opcode];
    const auto executeRead = [this, &info](uint8_t value) {
        (this->*info.instructionFunction)(value);
        finishInstruction();
    };
    const auto dummyPc = [this]() { (void)ramBig(PC()); };

    // Control flow and stack instructions have dedicated short bus sequences.
    switch (info.instruction) {
    case Instruction::BRK:
        switch (_step) {
        case 1: (void)fetchByte(); break; // Padding byte belongs to BRK's return PC.
        case 2: push(getHigh(PC())); break;
        case 3: push(getLow(PC())); break;
        case 4:
            if (_nmiSample) {
                _nmiVector = true;
                _nmiPending = false;
                _nmiAccepted = false;
            }
            push(static_cast<uint8_t>(status() | 0x30u));
            break;
        case 5:
            _low = ramBig(_nmiVector ? 0xfffa : 0xfffe);
            disableInterupts(true);
            break;
        case 6:
            PC(merge(_low, ramBig(_nmiVector ? 0xfffb : 0xffff)));
            finishInstruction();
            return;
        }
        ++_step;
        return;
    case Instruction::JSR:
        switch (_step) {
        case 1: _low = fetchByte(); break;
        case 2: (void)ramBig(stackAddress(S())); break;
        case 3: push(getHigh(PC())); break;
        case 4: push(getLow(PC())); break;
        case 5: PC(merge(_low, ramBig(PC()))); finishInstruction(); return;
        }
        ++_step;
        return;
    case Instruction::RTS:
        switch (_step) {
        case 1: dummyPc(); break;
        case 2: (void)ramBig(stackAddress(S())); break;
        case 3: _low = pull(); break;
        case 4: PC(merge(_low, pull())); break;
        case 5: dummyPc(); PC(wrapAddress(int{PC()} + 1)); finishInstruction(); return;
        }
        ++_step;
        return;
    case Instruction::RTI:
        switch (_step) {
        case 1: dummyPc(); break;
        case 2: (void)ramBig(stackAddress(S())); break;
        case 3: restoreStatus(pull()); break;
        case 4: _low = pull(); break;
        case 5: PC(merge(_low, pull())); finishInstruction(); return;
        }
        ++_step;
        return;
    case Instruction::PHA: case Instruction::PHP:
        if (_step == 1) dummyPc();
        else {
            push(info.instruction == Instruction::PHA ? A() : static_cast<uint8_t>(status() | 0x30u));
            finishInstruction();
            return;
        }
        ++_step;
        return;
    case Instruction::PLA: case Instruction::PLP:
        if (_step == 1) dummyPc();
        else if (_step == 2) (void)ramBig(stackAddress(S()));
        else {
            const uint8_t value = pull();
            if (info.instruction == Instruction::PLA) A(updateStatus(value));
            else restoreStatus(value);
            finishInstruction();
            return;
        }
        ++_step;
        return;
    case Instruction::JMP:
        if (_step == 1) _low = fetchByte();
        else if (_step == 2) {
            const uint8_t high = fetchByte();
            _effective = merge(_low, high);
            if (info.mode == Absolute) { PC(_effective); finishInstruction(); return; }
        } else if (_step == 3) _low = ramBig(_effective);
        else {
            PC(merge(_low, ramBig(indirectHighAddress(_effective))));
            finishInstruction();
            return;
        }
        ++_step;
        return;
    default: break;
    }

    if (info.mode == Relative) {
        if (_step == 1) {
            pollInterrupts(disableInterupts());
            const uint8_t offset = fetchByte();
            bool take = false;
            switch (info.instruction) {
            case Instruction::BCC: take = !carry(); break;
            case Instruction::BCS: take = carry(); break;
            case Instruction::BEQ: take = zero(); break;
            case Instruction::BNE: take = !zero(); break;
            case Instruction::BMI: take = signFlag(); break;
            case Instruction::BPL: take = !signFlag(); break;
            case Instruction::BVC: take = !overflowFlag(); break;
            case Instruction::BVS: take = overflowFlag(); break;
            default: throw std::logic_error("invalid branch instruction");
            }
            if (!take) { finishInstruction(); return; }
            _effective = relativeAddress(toSigned(offset));
            _crossed = isDifferentPage(PC(), _effective);
            _dummyAddress = merge(getLow(_effective), getHigh(PC()));
        } else if (_step == 2) {
            dummyPc();
            if (!_crossed) { PC(_effective); finishInstruction(); return; }
            PC(_dummyAddress);
        } else {
            pollInterrupts(disableInterupts());
            dummyPc();
            PC(_effective);
            finishInstruction();
            return;
        }
        ++_step;
        return;
    }

    if (info.mode == Implied || info.mode == Accumulator) {
        dummyPc();
        const uint8_t value = info.mode == Accumulator ? accumculator() : implied();
        executeRead(value);
        return;
    }
    if (info.mode == Immediate) {
        executeRead(fetchByte());
        return;
    }

    const Access access = accessFor(info.instruction);
    // All addressing sequences converge on one final access step. RMW adds
    // two writes there: unchanged data, then the ALU result. Stores never
    // enter the operand-read path (indexed dummy reads are separate below).
    uint8_t finalStep = 0;
    const auto indexAddress = [this](uint16_t base, uint8_t index) {
        _effective = wrapAddress(int{base} + index);
        _crossed = isDifferentPage(base, _effective);
        _dummyAddress = merge(getLow(_effective), getHigh(base));
    };
    switch (info.mode) {
    case ZeroPage:
        finalStep = 2;
        if (_step == 1) _effective = fetchByte();
        break;
    case ZeroPageX: case ZeroPageY:
        finalStep = 3;
        if (_step == 1) _pointer = fetchByte();
        else if (_step == 2) {
            (void)ramBig(_pointer);
            _effective = wrapByte(unsigned{_pointer} + (info.mode == ZeroPageX ? X() : Y()));
        }
        break;
    case Absolute:
        finalStep = 3;
        if (_step == 1) _low = fetchByte();
        else if (_step == 2) _effective = merge(_low, fetchByte());
        break;
    case AbsoluteX: case AbsoluteY:
        finalStep = 4;
        if (_step == 1) _low = fetchByte();
        else if (_step == 2) {
            const uint8_t high = fetchByte();
            indexAddress(merge(_low, high), info.mode == AbsoluteX ? X() : Y());
        } else if (_step == 3) {
            const uint8_t value = ramBig(_dummyAddress);
            if (access == Access::Read && !_crossed) { executeRead(value); return; }
        }
        break;
    case _IndirectX_:
        finalStep = 5;
        if (_step == 1) _pointer = fetchByte();
        else if (_step == 2) {
            (void)ramBig(_pointer);
            _pointer = wrapByte(unsigned{_pointer} + X());
        } else if (_step == 3) _low = ramBig(_pointer);
        else if (_step == 4) _effective = merge(_low, ramBig(wrapByte(unsigned{_pointer} + 1u)));
        break;
    case _Indirect_Y:
        finalStep = 5;
        if (_step == 1) _pointer = fetchByte();
        else if (_step == 2) _low = ramBig(_pointer);
        else if (_step == 3) {
            const uint8_t high = ramBig(wrapByte(unsigned{_pointer} + 1u));
            indexAddress(merge(_low, high), Y());
        } else if (_step == 4) {
            const uint8_t value = ramBig(_dummyAddress);
            if (access == Access::Read && !_crossed) { executeRead(value); return; }
        }
        break;
    default: throw std::logic_error("invalid instruction addressing mode");
    }

    if (_step >= finalStep) {
        _ramAddress = _effective;
        _saveTarget = MemorySaveTarget::Memory;
        if (_step == finalStep) {
            if (access == Access::Write) {
                (this->*info.instructionFunction)(0);
                finishInstruction();
                return;
            }
            _data = ramBig(_effective);
            if (access == Access::Read) { executeRead(_data); return; }
        } else if (_step == finalStep + 1) {
            store(_effective, _data);
        } else {
            (this->*info.instructionFunction)(_data);
            finishInstruction();
            return;
        }
    }
    ++_step;
}

void Cpu::saveState(matnes::StateWriter &out) const {
    out.u8(_opcode);
    out.u8(_step);
    out.u8(_low);
    out.u8(_data);
    out.u8(_pointer);
    out.u16(_effective);
    out.u16(_dummyAddress);
    for (const bool flag : {_crossed, _irqLine, _nmiLine, _nmiPending, _resetPending, _irqSample, _nmiSample,
                            _irqPending, _nmiAccepted, _interruptInhibitOnce, _nmiVector, _oldIrqMask}) {
        out.boolean(flag);
    }
    out.u8(static_cast<uint8_t>(_sequence));
    out.u8(_accumulator);
    out.u8(_xIndex);
    out.u8(_yIndex);
    out.u8(_status);
    out.u16(_programCounter);
    out.u8(_stackPointer);
    out.u8(_src1);
    out.u8(_src2);
    out.u64(_cycles);
    out.boolean(_pageCrossed);
    out.u16(_ramAddress);
    out.u8(static_cast<uint8_t>(_saveTarget));
    _bus.saveState(out);
}

void Cpu::loadState(matnes::StateReader &in) {
    using matnes::StateReader;
    Cpu next = *this; // Keeps the bus wiring; committed after a full parse.
    next._opcode = in.u8();
    next._step = StateReader::bounded<uint8_t>(in.u8(), 16, "CPU micro-step");
    next._low = in.u8();
    next._data = in.u8();
    next._pointer = in.u8();
    next._effective = in.u16();
    next._dummyAddress = in.u16();
    for (bool *flag : {&next._crossed, &next._irqLine, &next._nmiLine, &next._nmiPending, &next._resetPending,
                       &next._irqSample, &next._nmiSample, &next._irqPending, &next._nmiAccepted,
                       &next._interruptInhibitOnce, &next._nmiVector, &next._oldIrqMask}) {
        *flag = in.boolean();
    }
    next._sequence = static_cast<Sequence>(StateReader::bounded<uint8_t>(in.u8(), 3, "CPU interrupt sequence"));
    next._accumulator = in.u8();
    next._xIndex = in.u8();
    next._yIndex = in.u8();
    next._status = in.u8();
    next._programCounter = in.u16();
    next._stackPointer = in.u8();
    next._src1 = in.u8();
    next._src2 = in.u8();
    next._cycles = in.u64();
    next._pageCrossed = in.boolean();
    next._ramAddress = in.u16();
    next._saveTarget = static_cast<MemorySaveTarget>(StateReader::bounded<uint8_t>(in.u8(), 5, "CPU save target"));
    next._bus.loadState(in);
    *this = next;
}
