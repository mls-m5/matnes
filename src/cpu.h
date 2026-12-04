#pragma once

// http://nesdev.com/6502.txt

#include "bus.h"
#include <array>
#include <cstdint>
#include <stdexcept>

namespace matnes {
namespace cpu {

//// Convert between 8 and 16 bit integers

constexpr uint8_t getHigh(uint16_t value) {
    return static_cast<uint8_t>(value >> 8);
}

constexpr uint8_t getLow(uint16_t value) {
    return static_cast<uint8_t>(value & 0xffu);
}

constexpr uint16_t merge(uint8_t a, uint8_t b) {
    return static_cast<uint16_t>((unsigned{b} << 8) | a);
}

constexpr int8_t toSigned(uint8_t value) {
    // Subtract in a signed wide type before narrowing to the representable range.
    return static_cast<int8_t>(value < 0x80 ? int{value} : int{value} - 256);
}

constexpr bool isDifferentPage(uint16_t a, uint16_t b) {
    return (a >> 8) != (b >> 8);
}

constexpr uint8_t wrapByte(unsigned value) {
    return static_cast<uint8_t>(value & 0xffu);
}

constexpr uint16_t wrapAddress(int value) {
    return static_cast<uint16_t>(static_cast<unsigned>(value) & 0xffffu);
}

constexpr uint16_t stackAddress(uint8_t sp) { return uint16_t{0x0100} | sp; }

constexpr uint16_t indirectHighAddress(uint16_t address) {
    return static_cast<uint16_t>((address & 0xff00u) | wrapByte(unsigned{address} + 1u));
}

struct ArithmeticResult {
    uint8_t value;
    bool carry;
    bool overflow;
};

constexpr ArithmeticResult addWithCarry(uint8_t a, uint8_t operand, bool carry) {
    const uint16_t sum = static_cast<uint16_t>(unsigned{a} + operand + unsigned{carry});
    const uint8_t value = wrapByte(sum);
    return {value, sum > 0xffu, ((~(a ^ operand) & (a ^ value)) & 0x80) != 0};
}

constexpr ArithmeticResult subtractWithCarry(uint8_t a, uint8_t operand, bool carry) {
    // Complement-and-add preserves the ninth bit: carry means no borrow.
    const auto result = addWithCarry(a, static_cast<uint8_t>(operand ^ 0xffu), carry);
    return {result.value, result.carry, (((a ^ operand) & (a ^ result.value)) & 0x80) != 0};
}

class NotImplementedError : public std::logic_error {
    using logic_error::logic_error;
};

#undef X

class Cpu {
public:
    enum class MemorySaveTarget {
        Accumulator,
        X,
        Y,
        Memory,
        Immediate, // Read only though
        Implied,   // Specified in the command
    };

    constexpr Cpu() = default;

    constexpr bool connect(IBusComponent &component) {
        return _bus.connect(component);
    }

    // Cold start executes the seven reset bus cycles synchronously. A warm
    // reset can instead be requested and clocked with tick().
    void start();
    // Machine schedules the reset's seven cycles so peripherals advance too.
    constexpr void beginColdStart() { S(0); requestReset(); }
    // Scheduler hold only: no instruction/bus progress, but elapsed CPU time
    // advances. DMA transfers/RDY bus behavior are not implemented here.
    constexpr void holdCycle() { ++_cycles; }
    constexpr void requestReset() { _resetPending = true; }
    constexpr void setIrqLine(bool level) { _irqLine = level; }
    constexpr void setNmiLine(bool level) {
        if (level && !_nmiLine) _nmiPending = true;
        _nmiLine = level;
    }
    constexpr void observeBus(IBusObserver *observer) { _bus.observe(observer); }

    // State before opcode fetch. Cold start consumes seven reset cycles,
    // so the first instruction after start() has cycle 7.
    struct InstructionTrace {
        uint64_t cycle;
        uint16_t pc;
        std::optional<uint8_t> opcode;
        uint8_t a, x, y, p, sp;
        bool operator==(const InstructionTrace &) const = default;
    };

    void tick();

    [[nodiscard]] constexpr uint64_t cycles() const { return _cycles; }

    // The bus access the next tick() would make, found by running a copy of
    // this CPU against a probing bus: no side effects, nothing changes here.
    // DMA uses it to halt only on read cycles and to repeat the halted read.
    [[nodiscard]] std::optional<BusAccess> nextBusAccess() const {
        Cpu probe = *this;
        probe._bus.beginProbe();
        probe.tick();
        return probe._bus.probedAccess();
    }

    // ST1 savestates: registers, the instruction micro-step, interrupt lines
    // and latches, cycle count, internal RAM and the open-bus latch.
    void saveState(StateWriter &out) const;
    void loadState(StateReader &in);

    // Explicit diagnostic initialization, never used by normal ROM loading.
    void initializeTestState(const InstructionTrace &state) {
        if (!atInstructionBoundary()) throw std::logic_error("test state requires instruction boundary");
        PC(state.pc); A(state.a); X(state.x); Y(state.y);
        status(state.p); S(state.sp); _cycles = state.cycle;
    }

    [[nodiscard]] constexpr std::optional<InstructionTrace> instructionTrace() const {
        if (!atInstructionBoundary()) {
            return std::nullopt;
        }
        return InstructionTrace{_cycles, _programCounter, peek(_programCounter),
                                _accumulator, _xIndex, _yIndex, _status, _stackPointer};
    }

    [[nodiscard]] constexpr bool atInstructionBoundary() const {
        return _step == 0 && _sequence == Sequence::None && !_resetPending &&
               (_interruptInhibitOnce || (!_nmiAccepted && !_irqPending));
    }

    // Last value driven on the CPU data bus (what an unanswered read returns).
    [[nodiscard]] constexpr uint8_t openBus() const { return _bus.openBus(); }

    constexpr bool pokeRam(uint16_t address, uint8_t value) { return _bus.pokeRam(address, value); }
    std::span<uint8_t> systemRam() { return _bus.ramBytes(); }

    [[nodiscard]] constexpr std::optional<uint8_t> peek(uint16_t address) const {
        return _bus.peek(address);
    }

    // Internal data

    constexpr bool statusFlag(uint8_t index) const {
        return _status & (1 << index);
    }

    //! Set a status flag to a spcific value
    constexpr void statusFlag(uint8_t index, bool value) {
        const auto mask = static_cast<uint8_t>(1u << index);
        _status = static_cast<uint8_t>((_status & static_cast<uint8_t>(mask ^ 0xffu)) |
                                      (value ? mask : 0u));
    }

    constexpr void A(uint8_t value) {
        _accumulator = value;
    }

    constexpr auto &A() {
        return _accumulator;
    }

    [[nodiscard]] constexpr auto A() const {
        return _accumulator;
    }

    [[nodiscard]] constexpr auto X() const {
        return _xIndex;
    }

    constexpr void X(uint8_t value) {
        _xIndex = value;
    }

    [[nodiscard]] constexpr auto Y() const {
        return _yIndex;
    }

    constexpr void Y(uint8_t value) {
        _yIndex = value;
    }

    [[nodiscard]] constexpr auto stack() const {
        return _stackPointer;
    }

    constexpr void stack(uint8_t value) {
        _stackPointer = value;
    }

    [[nodiscard]] constexpr auto PC() const {
        return _programCounter;
    }

    constexpr void PC(uint16_t value) {
        _programCounter = value;
    }

    constexpr void PCH(uint8_t value) {
        PC(merge(getLow(PC()), value));
    }

    constexpr void PCL(uint8_t value) {
        PC(merge(value, getHigh(PC())));
    }

    constexpr uint8_t pull() {
        _stackPointer = wrapByte(unsigned{_stackPointer} + 1u);
        return ramBig(stackAddress(_stackPointer));
    }

    constexpr uint16_t pullBig() {
        const uint8_t low = pull();
        const uint8_t high = pull();
        return merge(low, high);
    }

    constexpr void push(uint8_t value) {
        store(stackAddress(_stackPointer), value);
        _stackPointer = wrapByte(unsigned{_stackPointer} + 0xffu);
    }

    constexpr void pushBig(uint16_t value) {
        push(getHigh(value));
        push(getLow(value));
    }

    //! S is for stack
    [[nodiscard]] constexpr uint8_t S() const {
        return _stackPointer;
    }

    constexpr void S(uint8_t value) {
        _stackPointer = value;
    }

    //! P is for processor status
    [[nodiscard]] constexpr uint8_t status() const {
        return _status;
    }

    constexpr void status(uint8_t value) {
        _status = value;
    }

    // Status flags ----------------------------

    //! C
    [[nodiscard]] constexpr bool carry() const {
        return statusFlag(0);
    }

    constexpr void carry(bool value) {
        statusFlag(0, value);
    }

    //! Z
    [[nodiscard]] constexpr bool zero() const {
        return statusFlag(1);
    }

    constexpr void zero(bool value) {
        statusFlag(1, value);
    }

    constexpr auto updateZero(uint8_t value) {
        zero(value);
        return value;
    }

    //! I
    [[nodiscard]] constexpr bool disableInterupts() const {
        return statusFlag(2);
    }

    constexpr void disableInterupts(bool value) {
        statusFlag(2, value);
    }

    //! D
    [[nodiscard]] constexpr bool decimalFlag() const {
        return statusFlag(3);
    }

    constexpr void decimalFlag(bool value) {
        statusFlag(3, value);
    }

    //! B
    [[nodiscard]] constexpr bool softwareInterupt() const {
        return statusFlag(4);
    }

    constexpr void softwareInterupt(bool value) {
        statusFlag(4, value);
    }

    //! V
    [[nodiscard]] constexpr bool overflowFlag() const {
        return statusFlag(6);
    }

    constexpr void overflowFlag(bool value) {
        statusFlag(6, value);
    }

    //! S
    [[nodiscard]] constexpr bool signFlag() const {
        return statusFlag(7);
    }

    constexpr void signFlag(bool value) {
        statusFlag(7, value);
    }

    constexpr auto updateSign(uint8_t value) {
        signFlag(value & (1 << 7));
        return value;
    }

    //! This flag does not really exists but sometimes it needs to be set before
    //! pushing the status to the stack
    constexpr auto bFlag(bool value) {
        statusFlag(4, value);
    }

    // -----------------------

    [[nodiscard]] constexpr uint8_t ram(uint8_t index1, uint8_t index2 = 0) {
        return _bus.read(merge(index1, index2));
    }

    // Reference ram directly with a uint16_t
    [[nodiscard]] constexpr uint8_t ramBig(uint16_t address) {
        return _bus.read(address);
    }

    constexpr void store(uint16_t address, uint8_t value) {
        _bus.write(address, value);
    }

    // Store to the current address
    constexpr void store(uint8_t value) {
        switch (_saveTarget) {
        case MemorySaveTarget::Memory:
            store(_ramAddress, value);
            break;
        case MemorySaveTarget::Accumulator:
            A(value);
            break;
        case MemorySaveTarget::X:
            X(value);
            break;
        case MemorySaveTarget::Y:
            Y(value);
            break;
        default:
            break;
        }
    }

    // Load from the current address
    constexpr uint8_t load() {
        return ramBig(_ramAddress);
    }

    //! The current instruction
    [[nodiscard]] constexpr uint8_t instruction() {
        return ramBig(_programCounter);
    }

    //! Argument 1
    [[nodiscard]] constexpr uint8_t src() const {
        //        return _ram.at(_programCounter + 1);
        return _src1;
    }

    constexpr void src(uint8_t value) {
        _src1 = value;
    }

    constexpr void src2(uint8_t value) {
        _src2 = value;
    }

    constexpr void srcBig(uint16_t value) {
        _src1 = getLow(value);
        _src2 = getHigh(value);
    }

    // Argument 2
    [[nodiscard]] constexpr uint8_t src2() const {
        return _src2;
    }

    // Composite src
    constexpr uint16_t srcBig() const {
        return merge(src(), src2());
    }

    // Set sign and zero bits
    constexpr uint8_t updateStatus(uint8_t value) {
        updateSign(value);
        updateZero(!value);
        return value;
    }

    constexpr uint8_t updateOverflow(uint8_t value) {
        overflowFlag(value & 0x80);
        return value;
    }

    //! Note that the argument is int8_t (signed)
    constexpr uint16_t relativeAddress(int8_t value) const {
        return wrapAddress(int{_programCounter} + value);
    }

    //! Function used by B.. functions
    // Semantic helper for constexpr/direct instruction tests. tick() schedules
    // branch bus accesses with its microstep state, never a delay countdown.
    constexpr void branch(uint8_t offset) {
        _programCounter = relativeAddress(toSigned(offset));
    }

    // ---------------------- Instructions -------------------------------------

    constexpr void ADC(uint8_t memory) {
        const auto result = addWithCarry(A(), memory, carry());
        A(updateStatus(result.value));
        overflowFlag(result.overflow);
        carry(result.carry);
    }

    constexpr void AND(uint8_t memory) {
        A(updateStatus(A() & memory));
    }

    constexpr void ASL(uint8_t memory) {
        carry(memory & (1 << 7));
        store(updateStatus(wrapByte(unsigned{memory} << 1)));
    }

    constexpr void BCC(uint8_t memory) {
        if (!carry()) {
            branch(memory);
        }
    }

    constexpr void BCS(uint8_t memory) {
        if (carry()) {
            branch(memory);
        }
    }

    constexpr void BEQ(uint8_t memory) {
        if (zero()) {
            branch(memory);
        }
    }

    constexpr void BIT(uint8_t memory) {
        zero((A() & memory) == 0);
        signFlag((memory & 0x80u) != 0);
        overflowFlag((memory & 0x40u) != 0);
    }

    constexpr void BMI(uint8_t memory) {
        if (signFlag()) {
            branch(memory);
        }
    }

    constexpr void BNE(uint8_t memory) {
        if (!zero()) {
            branch(memory);
        }
    }

    constexpr void BPL(uint8_t memory) {
        if (!signFlag()) {
            branch(memory);
        }
    }

    constexpr void BRK(uint8_t) {
        _programCounter = wrapAddress(int{_programCounter} + 1);
        pushBig(_programCounter);
        push(static_cast<uint8_t>(status() | 0x30u));
        disableInterupts(true);
        _programCounter = merge(ramBig(0xFFFE), ramBig(0xFFFF));
    }

    constexpr void BVC(uint8_t memory) {
        if (!overflowFlag()) {
            branch(memory);
        }
    }

    constexpr void BVS(uint8_t memory) {
        if (overflowFlag()) {
            branch(memory);
        }
    }

    constexpr void CLC(uint8_t = 0) {
        carry(false);
    }

    constexpr void CLD(uint8_t = 0) {
        decimalFlag(false);
    }

    constexpr void CLI(uint8_t = 0) {
        disableInterupts(false);
    }

    constexpr void CLV(uint8_t = 0) {
        overflowFlag(false);
    }

    constexpr void compare(uint8_t reg, uint8_t memory) {
        updateStatus(wrapByte(unsigned{reg} + 0x100u - memory));
        carry(reg >= memory);
    }

    constexpr void CMP(uint8_t memory) { compare(A(), memory); }
    constexpr void CPX(uint8_t memory) { compare(X(), memory); }
    constexpr void CPY(uint8_t memory) { compare(Y(), memory); }

    constexpr void DEC(uint8_t memory) {
        store(updateStatus(wrapByte(unsigned{memory} + 0xffu)));
    }

    constexpr void DEX(uint8_t = 0) {
        X(updateStatus(wrapByte(unsigned{X()} + 0xffu)));
    }

    constexpr void DEY(uint8_t = 0) {
        Y(updateStatus(wrapByte(unsigned{Y()} + 0xffu)));
    }

    constexpr void EOR(uint8_t memory) {
        A(updateStatus(A() ^ memory));
    }

    constexpr void INC(uint8_t memory) {
        store(updateStatus(wrapByte(unsigned{memory} + 1u)));
    }

    constexpr void INX(uint8_t = 0) {
        X(updateStatus(wrapByte(unsigned{X()} + 1u)));
    }

    constexpr void INY(uint8_t = 0) {
        Y(updateStatus(wrapByte(unsigned{Y()} + 1u)));
    }

    constexpr void JMP(uint8_t = 0) {
        _programCounter = _ramAddress;
    }

    constexpr void JSR(uint8_t = 0) {
        _programCounter = wrapAddress(int{_programCounter} - 1);
        pushBig(_programCounter);
        _programCounter = srcBig();
    }

    constexpr void LDA(uint8_t memory) {
        A(updateStatus(memory));
    }

    constexpr void LDX(uint8_t memory) {
        X(updateStatus(memory));
    }

    constexpr void LDY(uint8_t memory) {
        Y(updateStatus(memory));
    }

    constexpr void LSR(uint8_t memory) {
        carry((memory & 1u) != 0);
        store(updateStatus(memory >> 1));
    }

    constexpr void NOP(uint8_t = 0) {
        // Doing nothing for a while...
    }

    constexpr void ORA(uint8_t value) {
        A(updateStatus(A() | value));
    }

    constexpr void PHA(uint8_t = 0) {
        push(A());
    }

    constexpr void PHP(uint8_t = 0) {
        push(static_cast<uint8_t>(status() | 0x30u));
    }

    constexpr void PLA(uint8_t = 0) {
        A(updateStatus(pull()));
    }

    constexpr void restoreStatus(uint8_t value) {
        // B is a stack annotation, not a physical latch; unused bit 5 reads 1.
        status(static_cast<uint8_t>((value & 0xefu) | 0x20u));
    }

    constexpr void PLP(uint8_t = 0) {
        restoreStatus(pull());
    }

    constexpr void ROL(uint8_t memory) {
        const unsigned value = (unsigned{memory} << 1) | unsigned{carry()};
        carry((value & 0x100u) != 0);
        store(updateStatus(wrapByte(value)));
    }

    constexpr void ROR(uint8_t memory) {
        const unsigned value = unsigned{memory} | (unsigned{carry()} << 8);
        carry((memory & 1u) != 0);
        store(updateStatus(static_cast<uint8_t>(value >> 1)));
    }

    constexpr void RTI(uint8_t = 0) {
        restoreStatus(pull());
        _programCounter = pullBig();
    }

    constexpr void RTS(uint8_t = 0) {
        _programCounter = wrapAddress(int{pullBig()} + 1);
    }

    constexpr void SBC(uint8_t value) {
        const auto result = subtractWithCarry(A(), value, carry());
        A(updateStatus(result.value));
        overflowFlag(result.overflow);
        carry(result.carry);
    }

    // set flags

    constexpr void SEC(uint8_t = 0) {
        carry(true);
    }

    constexpr void SED(uint8_t = 0) {
        decimalFlag(true);
    }

    constexpr void SEI(uint8_t = 0) {
        disableInterupts(true);
    }

    // ---------------------- Unofficial instructions --------------------------
    // Read-modify-write combinations write the shifted/stepped value (as the
    // official RMW), then apply the second operation to the registers.

    constexpr void SLO(uint8_t memory) {
        carry((memory & 0x80u) != 0);
        const auto value = wrapByte(unsigned{memory} << 1);
        store(value);
        A(updateStatus(A() | value));
    }
    constexpr void RLA(uint8_t memory) {
        const unsigned shifted = (unsigned{memory} << 1) | unsigned{carry()};
        carry((shifted & 0x100u) != 0);
        const auto value = wrapByte(shifted);
        store(value);
        A(updateStatus(A() & value));
    }
    constexpr void SRE(uint8_t memory) {
        carry((memory & 1u) != 0);
        const auto value = static_cast<uint8_t>(memory >> 1);
        store(value);
        A(updateStatus(A() ^ value));
    }
    constexpr void RRA(uint8_t memory) {
        const auto value = static_cast<uint8_t>((memory >> 1) | (carry() ? 0x80u : 0u));
        carry((memory & 1u) != 0);
        store(value);
        ADC(value);
    }
    constexpr void SAX(uint8_t = 0) { store(static_cast<uint8_t>(A() & X())); }
    constexpr void LAX(uint8_t memory) {
        A(memory);
        X(updateStatus(memory));
    }
    constexpr void DCP(uint8_t memory) {
        const auto value = wrapByte(unsigned{memory} + 0xffu);
        store(value);
        compare(A(), value);
    }
    constexpr void ISB(uint8_t memory) {
        const auto value = wrapByte(unsigned{memory} + 1u);
        store(value);
        SBC(value);
    }
    constexpr void ANC(uint8_t memory) {
        AND(memory);
        carry(signFlag());
    }
    constexpr void ALR(uint8_t memory) {
        const auto value = static_cast<uint8_t>(A() & memory);
        carry((value & 1u) != 0);
        A(updateStatus(static_cast<uint8_t>(value >> 1)));
    }
    constexpr void ARR(uint8_t memory) {
        const auto value = static_cast<uint8_t>(((A() & memory) >> 1) | (carry() ? 0x80u : 0u));
        A(updateStatus(value));
        carry((value & 0x40u) != 0);
        overflowFlag((((value >> 6) ^ (value >> 5)) & 1u) != 0);
    }
    constexpr void SBX(uint8_t memory) {
        const auto value = static_cast<uint8_t>(A() & X());
        X(updateStatus(wrapByte(unsigned{value} + 0x100u - memory)));
        carry(value >= memory);
    }
    constexpr void LAS(uint8_t memory) {
        const auto value = static_cast<uint8_t>(memory & S());
        S(value);
        X(value);
        A(updateStatus(value));
    }
    // SHA/SHX/SHY/TAS store reg AND (high byte of the base address + 1); when
    // indexing crossed a page that value also replaces the address high byte.
    constexpr void storeHighAnd(uint8_t reg) {
        const auto value = static_cast<uint8_t>(reg & wrapByte(unsigned{getHigh(_dummyAddress)} + 1u));
        if (_crossed) _ramAddress = merge(getLow(_ramAddress), value);
        store(value);
    }
    constexpr void SHA(uint8_t = 0) { storeHighAnd(static_cast<uint8_t>(A() & X())); }
    constexpr void SHX(uint8_t = 0) { storeHighAnd(X()); }
    constexpr void SHY(uint8_t = 0) { storeHighAnd(Y()); }
    constexpr void TAS(uint8_t = 0) {
        S(static_cast<uint8_t>(A() & X()));
        storeHighAnd(S());
    }
    // Unstable on real chips; ANE uses the common magic constant $EE.
    constexpr void ANE(uint8_t memory) { A(updateStatus(static_cast<uint8_t>((A() | 0xeeu) & X() & memory))); }
    // LXA: magic $FF (A = X = immediate), as blargg's instr_test expects.
    constexpr void LXA(uint8_t memory) {
        A(memory);
        X(updateStatus(memory));
    }

    // Store to memory

    constexpr void STA(uint8_t = 0) {
        store(A());
    }

    constexpr void STX(uint8_t = 0) {
        store(X());
    }

    constexpr void STY(uint8_t = 0) {
        store(Y());
    }

    // Translate instructions

    constexpr void TAX(uint8_t = 0) {
        X(updateStatus(A()));
    }

    constexpr void TAY(uint8_t = 0) {
        Y(updateStatus(A()));
    }

    constexpr void TSX(uint8_t = 0) {
        X(updateStatus(S()));
    }

    constexpr void TXA(uint8_t = 0) {
        A(updateStatus(X()));
    }

    constexpr void TXS(uint8_t = 0) {
        S(X());
    }

    constexpr void TYA(uint8_t = 0) {
        A(updateStatus(Y()));
    }

    // ---------------------- Memory modes -------------------------------------
    [[nodiscard]] constexpr uint8_t accumculator() {
        _saveTarget = MemorySaveTarget::Accumulator;
        return _accumulator;
    }

    [[nodiscard]] constexpr uint8_t immediate() {
        _saveTarget = MemorySaveTarget::Immediate;
        return src();
    }

    // Zero page absolute
    [[nodiscard]] constexpr uint8_t zeroPage() {
        _saveTarget = MemorySaveTarget::Memory;
        _ramAddress = src();
        return ram(src());
    }

    [[nodiscard]] constexpr uint8_t zeroPageX() {
        _saveTarget = MemorySaveTarget::Memory;
        _ramAddress = wrapByte(unsigned{src()} + X());
        return ramBig(_ramAddress);
    }

    [[nodiscard]] constexpr uint8_t zeroPageY() {
        _saveTarget = MemorySaveTarget::Memory;
        _ramAddress = wrapByte(unsigned{src()} + Y());
        return ramBig(_ramAddress);
    }

    [[nodiscard]] constexpr uint8_t absolute() {
        _saveTarget = MemorySaveTarget::Memory;
        return ramBig(_ramAddress = srcBig());
    }

    [[nodiscard]] constexpr uint8_t absoluteX() {
        _saveTarget = MemorySaveTarget::Memory;
        return indexed(srcBig(), X());
    }

    [[nodiscard]] constexpr uint8_t absoluteY() {
        _saveTarget = MemorySaveTarget::Memory;
        return indexed(srcBig(), Y());
    }

    [[nodiscard]] constexpr uint8_t implied() {
        _saveTarget = MemorySaveTarget::Implied;
        return 0;
    }

    // Branch handlers receive the raw signed displacement, not target memory.
    [[nodiscard]] constexpr uint8_t relative() {
        _saveTarget = MemorySaveTarget::Immediate;
        return src();
    }

    constexpr uint16_t zeroPagePointer(uint8_t address) {
        const uint8_t low = ramBig(address);
        const uint8_t high = ramBig(wrapByte(unsigned{address} + 1u));
        return merge(low, high);
    }

    [[nodiscard]] constexpr uint8_t indexed(uint16_t base, uint8_t index) {
        _ramAddress = wrapAddress(int{base} + index);
        _pageCrossed = isDifferentPage(base, _ramAddress);
        return ramBig(_ramAddress);
    }

    [[nodiscard]] constexpr bool pageCrossed() const { return _pageCrossed; }

    // Pre-calculated indirect
    [[nodiscard]] constexpr uint8_t indirectX() {
        _saveTarget = MemorySaveTarget::Memory;
        _ramAddress = zeroPagePointer(wrapByte(unsigned{src()} + X()));
        return ramBig(_ramAddress);
    }

    // Post calculated indirect
    [[nodiscard]] constexpr uint8_t indirectY() {
        _saveTarget = MemorySaveTarget::Memory;
        return indexed(zeroPagePointer(src()), Y());
    }

    // Only used for the JMP instruction
    // JMP (Operand)
    // Also known as absolute indirect
    [[nodiscard]] constexpr uint8_t absoluteIndirect() {
        _saveTarget = MemorySaveTarget::Memory;
        const uint16_t pointer = srcBig();
        const uint8_t low = ramBig(pointer);
        const uint8_t high = ramBig(indirectHighAddress(pointer));
        _ramAddress = merge(low, high);
        // JMP needs the target address only, not a read at its destination.
        return 0;
    }

    // Not used for the nes
    [[nodiscard]] constexpr uint8_t indirect() {
        _saveTarget = MemorySaveTarget::Memory;
        return ramBig(srcBig());
    }

    // ----------------------------------------------------------

    //    // Use to send in to functions that requires constexpr references
    //    [[nodiscard]] constexpr uint8_t currentMemory() {
    //        return ram(_ramAddress);
    //    }

private:
    enum class Sequence { None, Reset, Irq, Nmi };
    void clockInstruction();
    void clockSequence();
    void finishInstruction();
    void pollInterrupts(bool masked);
    uint8_t fetchByte();

    uint8_t _opcode = 0;
    uint8_t _step = 0;
    uint8_t _low = 0;
    uint8_t _data = 0;
    uint8_t _pointer = 0;
    uint16_t _effective = 0;
    uint16_t _dummyAddress = 0;
    bool _crossed = false;
    bool _irqLine = false;
    bool _nmiLine = false;
    bool _nmiPending = false;
    bool _resetPending = false;
    bool _irqSample = false;
    bool _nmiSample = false;
    bool _irqPending = false;
    bool _nmiAccepted = false;
    bool _interruptInhibitOnce = false;
    bool _nmiVector = false;
    bool _oldIrqMask = false;
    Sequence _sequence = Sequence::None;

    // startup state:
    // https://wiki.nesdev.com/w/index.php/CPU_power_up_state#cite_note-reset-stack-push-3

    // Registers
    uint8_t _accumulator = 0;
    uint8_t _xIndex = 0;
    uint8_t _yIndex = 0;
    uint8_t _status = 1 << 5; // also called P
    uint16_t _programCounter = 0;
    uint8_t _stackPointer = 0xfd;
    uint8_t _src1 = 0;
    uint8_t _src2 = 0;

    uint64_t _cycles = 0;

    bool _pageCrossed = false;
    uint16_t _ramAddress = 0;
    MemorySaveTarget _saveTarget = MemorySaveTarget::Memory;

    Bus _bus;
};

} // namespace cpu
} // namespace matnes
