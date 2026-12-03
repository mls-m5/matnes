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
    const cpu::Cpu &cpu() const { return _cpu; }

private:
    bool write(uint16_t, uint8_t) override;
    std::optional<uint8_t> read(uint16_t) override;
    std::optional<uint8_t> peek(uint16_t) const override;

    std::string _prg;
    cpu::Cpu _cpu;
};

} // namespace matnes
