#include "machine.h"

#include <limits>
#include <stdexcept>
#include <utility>

namespace matnes {
Machine::Machine(cartrige::RomData rom)
    : Machine(std::make_unique<Cartridge>(std::move(rom)), std::make_unique<PpuClockCounter>(),
              std::make_unique<ApuClockCounter>()) {}

Machine::Machine(std::unique_ptr<Cartridge> cartridge, std::unique_ptr<IPpuClock> ppu,
                 std::unique_ptr<IApuClock> apu)
    : _cartridge(std::move(cartridge)), _ppu(std::move(ppu)), _apu(std::move(apu)) {
    if (!_cartridge || !_ppu || !_apu) throw std::invalid_argument("Machine requires cartridge, PPU clock and APU clock");
    if (!_cpu.connect(*_cartridge)) throw std::logic_error("could not connect cartridge to CPU");
    _cpu.beginColdStart();
    // Reset goes through the very same scheduler as every subsequent cycle.
    for (unsigned cycle = 0; cycle < 7; ++cycle) tickCpuCycle();
}

void Machine::tickCpuCycle() {
    if (_stallRemaining != 0) {
        _cpu.holdCycle();
        --_stallRemaining;
    } else {
        _cpu.tick();
    }
    ++_clocks.cpuCycles;
    _cartridge->clockCpu();
    ++_clocks.mapperCycles;
    _apu->clockCpu();
    ++_clocks.apuCycles;
    for (unsigned dot = 0; dot < 3; ++dot) {
        _ppu->clockDot(*_cartridge);
        ++_clocks.ppuDots;
        // Sample each dot, not just the final level: an asserted/deasserted
        // pulse inside this CPU cycle must still reach the CPU's edge latch.
        _cpu.setNmiLine(_ppu->nmiAsserted());
    }
    // These levels are available to the following CPU tick's interrupt poll.
    _cpu.setIrqLine(_cartridge->irqPending() || _apu->irqPending());
}

void Machine::stallCpuCycles(uint64_t cycles) {
    if (cycles > std::numeric_limits<uint64_t>::max() - _stallRemaining) {
        throw std::overflow_error("CPU stall cycle count overflow");
    }
    _stallRemaining += cycles;
}

bool Machine::runUntilFrame(uint64_t maxCycles) {
    const uint64_t frame = _ppu->frameNumber();
    for (uint64_t cycle = 0; cycle < maxCycles; ++cycle) {
        tickCpuCycle();
        if (_ppu->frameNumber() != frame) return true;
    }
    return false;
}
} // namespace matnes
