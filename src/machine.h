#pragma once

#include "cpu.h"
#include "cpu_io_map.h"
#include "machine_devices.h"
#include <memory>

namespace matnes {
struct MachineClocks {
    uint64_t cpuCycles = 0;
    uint64_t mapperCycles = 0;
    uint64_t apuCycles = 0;
    uint64_t ppuDots = 0;
};

// One deterministic machine clock owner. The default peripherals are explicitly
// counting doubles until real PPU/APU implementations replace those interfaces.
class Machine {
public:
    explicit Machine(cartrige::RomData rom);
    Machine(std::unique_ptr<Cartridge> cartridge, std::unique_ptr<IPpu> ppu,
            std::unique_ptr<IApu> apu, std::unique_ptr<IControllerPorts> controllers = nullptr);
    Machine(const Machine &) = delete;
    Machine &operator=(const Machine &) = delete;
    Machine(Machine &&) = delete;
    Machine &operator=(Machine &&) = delete;

    void tickCpuCycle();
    void tick() { tickCpuCycle(); } // Compatibility with CPU diagnostic callers.
    bool runUntilFrame(uint64_t maxCycles);
    void stallCpuCycles(uint64_t cycles);
    uint64_t stalledCyclesRemaining() const { return _stallRemaining; }
    void requestReset() { _cpu.requestReset(); }
    // Rebase diagnostic CPU trace state only, never the device clock history.
    void initializeTestState(const cpu::Cpu::InstructionTrace &state) { _cpu.initializeTestState(state); }
    void observeBus(IBusObserver *observer) { _cpu.observeBus(observer); }
    std::optional<uint8_t> peek(uint16_t address) const { return _cpu.peek(address); }
    std::optional<cpu::Cpu::InstructionTrace> instructionTrace() const {
        if (_stallRemaining != 0) return std::nullopt;
        return _cpu.instructionTrace();
    }
    const cpu::Cpu &cpu() const { return _cpu; }
    const Cartridge &cartridge() const { return *_cartridge; }
    const MachineClocks &clocks() const { return _clocks; }
    const IPpu &ppuClock() const { return *_ppu; }
    const IApu &apuClock() const { return *_apu; }
    const IControllerPorts &controllers() const { return *_controllers; }
    // Last page written to $4014. Only recorded: the copy and stall are C3.
    std::optional<uint8_t> pendingOamDmaPage() const { return _oamDma.page; }
    uint8_t openBus() const { return _cpu.openBus(); }
private:
    struct OamDmaRequest final : IOamDmaPort {
        void requestOamDma(uint8_t value) override { page = value; }
        std::optional<uint8_t> page;
    };
    std::unique_ptr<Cartridge> _cartridge;
    std::unique_ptr<IPpu> _ppu;
    std::unique_ptr<IApu> _apu;
    std::unique_ptr<IControllerPorts> _controllers;
    OamDmaRequest _oamDma;
    CpuIoMap _io;
    cpu::Cpu _cpu;
    MachineClocks _clocks;
    uint64_t _stallRemaining = 0;
};
} // namespace matnes
