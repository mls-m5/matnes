#pragma once

#include "cpu.h"
#include "loadnes.h"

namespace matnes {

// A CPU-only machine for running mapper 0 diagnostics. No PPU/APU yet.
class NromMachine : private IBusComponent {
public:
    explicit NromMachine(cartrige::RomData);
    NromMachine(const NromMachine &) = delete;
    NromMachine &operator=(const NromMachine &) = delete;

    void tick();
    void requestReset() { _cpu.requestReset(); }
    void initializeTestState(const cpu::Cpu::InstructionTrace &state) { _cpu.initializeTestState(state); }
    const cpu::Cpu &cpu() const { return _cpu; }

private:
    bool write(uint16_t, uint8_t) override;
    std::optional<uint8_t> read(uint16_t) override;
    std::optional<uint8_t> peek(uint16_t) const override;

    // Diagnostic test-board PRG-RAM; no battery/save-file behavior implied.
    std::array<uint8_t, 8192> _prgRam{};
    std::string _prg;
    cpu::Cpu _cpu;
};

} // namespace matnes
