#include "machine.h"

#include <limits>
#include <stdexcept>
#include <utility>

namespace matnes {
Machine::Machine(cartrige::RomData rom, std::optional<Region> region)
    : Machine(std::make_unique<Cartridge>(std::move(rom)), std::make_unique<PpuClockCounter>(),
              std::make_unique<ApuClockCounter>(), nullptr, region) {}

namespace {
template <typename T> T &required(const std::unique_ptr<T> &device) {
    if (!device) throw std::invalid_argument("Machine requires cartridge, PPU clock and APU clock");
    return *device;
}
Region machineRegion(const Cartridge &cartridge, std::optional<Region> explicitRegion) {
    if (explicitRegion) return *explicitRegion;
    if (cartridge.profile()) return cartridge.profile()->region;
    return Region::Ntsc;
}
std::unique_ptr<IControllerPorts> orDefault(std::unique_ptr<IControllerPorts> controllers) {
    return controllers ? std::move(controllers) : std::make_unique<ControllerPortsCounter>();
}
}

Machine::Machine(std::unique_ptr<Cartridge> cartridge, std::unique_ptr<IPpu> ppu,
                 std::unique_ptr<IApu> apu, std::unique_ptr<IControllerPorts> controllers,
                 std::optional<Region> region)
    : _cartridge(std::move(cartridge)), _ppu(std::move(ppu)), _apu(std::move(apu)),
      _controllers(orDefault(std::move(controllers))),
      _io(required(_cartridge), required(_ppu), required(_apu), *_controllers, _oamDma),
      _timing(timingFor(machineRegion(*_cartridge, region))) {
    // RAM stays inside Bus; every other CPU address is decoded by _io.
    if (!_cpu.connect(_io)) throw std::logic_error("could not connect CPU address map");
    _ppu->attachCartridge(*_cartridge);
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
    // NTSC: exactly 3 dots. PAL: 3 or 4 dots, 16 per 5 CPU cycles.
    const unsigned dots = ppuDotsForCpuCycle(_timing, _ppuPhase);
    for (unsigned dot = 0; dot < dots; ++dot) {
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
