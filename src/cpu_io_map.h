#pragma once

#include "machine_devices.h"

namespace matnes {
// NES CPU address decoding outside internal RAM ($0000..1FFF stays in Bus).
// Each address and direction has exactly one owner; nothing answers $4018..401F
// or a read of $4014, so those reads see open bus.
enum class CpuPort : uint8_t { None, PpuRegister, ApuRegister, ApuStatus, OamDma, ControllerStrobe, Controller, Cartridge };

constexpr CpuPort cpuReadOwner(uint16_t address) {
    if (address < 0x2000) return CpuPort::None; // Internal RAM, owned by Bus.
    if (address < 0x4000) return CpuPort::PpuRegister;
    if (address == 0x4015) return CpuPort::ApuStatus;
    if (address == 0x4016 || address == 0x4017) return CpuPort::Controller;
    if (address < 0x4020) return CpuPort::None;
    return CpuPort::Cartridge;
}
constexpr CpuPort cpuWriteOwner(uint16_t address) {
    if (address < 0x2000) return CpuPort::None;
    if (address < 0x4000) return CpuPort::PpuRegister;
    if (address <= 0x4013 || address == 0x4015 || address == 0x4017) return CpuPort::ApuRegister;
    if (address == 0x4014) return CpuPort::OamDma;
    if (address == 0x4016) return CpuPort::ControllerStrobe;
    if (address < 0x4020) return CpuPort::None;
    return CpuPort::Cartridge;
}
constexpr uint8_t ppuRegisterIndex(uint16_t address) { return static_cast<uint8_t>(address & 7u); }

class CpuIoMap final : public IBusComponent {
public:
    CpuIoMap(Cartridge &cartridge, IPpu &ppu, IApu &apu, IControllerPorts &controllers, IOamDmaPort &dma)
        : _cartridge(cartridge), _ppu(ppu), _apu(apu), _controllers(controllers), _dma(dma) {}

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override { return readWithOpenBus(address, 0); }
    std::optional<uint8_t> peek(uint16_t address) const override { return peekWithOpenBus(address, 0); }
    std::optional<uint8_t> readWithOpenBus(uint16_t address, uint8_t openBus) override;
    std::optional<uint8_t> peekWithOpenBus(uint16_t address, uint8_t openBus) const override;
    // $8000-$FFFF always belongs to the cartridge.
    const uint8_t *readWindow(uint16_t address) const override { return _cartridge.prgWindow(address); }
    const uint32_t *readWindowGeneration() const override { return &_cartridge.mapGeneration(); }

private:
    Cartridge &_cartridge;
    IPpu &_ppu;
    IApu &_apu;
    IControllerPorts &_controllers;
    IOamDmaPort &_dma;
};
} // namespace matnes
