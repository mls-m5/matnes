#include "cpu_io_map.h"

namespace matnes {
namespace {
constexpr uint8_t controllerBits = 0x1f;
constexpr uint8_t apuStatusOpenBit = 0x20;
}

bool CpuIoMap::write(uint16_t address, uint8_t value) {
    switch (cpuWriteOwner(address)) {
    case CpuPort::PpuRegister:
        _cartridge.ppuRegisterWrite(ppuRegisterIndex(address), value); // MMC5 snoops $2000/$2001.
        _ppu.writeRegister(ppuRegisterIndex(address), value);
        return true;
    case CpuPort::ApuRegister: _apu.writeRegister(address, value); return true;
    case CpuPort::OamDma: _dma.requestOamDma(value); return true;
    case CpuPort::ControllerStrobe: _controllers.writeStrobe(value); return true;
    case CpuPort::Cartridge:
        _ppu.sync(); // A mapper write may switch CHR banks or mirroring.
        return _cartridge.write(address, value);
    default: return false;
    }
}

std::optional<uint8_t> CpuIoMap::readWithOpenBus(uint16_t address, uint8_t openBus) {
    switch (cpuReadOwner(address)) {
    case CpuPort::PpuRegister: return _ppu.readRegister(ppuRegisterIndex(address));
    case CpuPort::ApuStatus:
        return static_cast<uint8_t>((_apu.readStatus() & ~apuStatusOpenBit) | (openBus & apuStatusOpenBit));
    case CpuPort::Controller:
        return static_cast<uint8_t>((_controllers.read(address & 1u) & controllerBits) | (openBus & ~controllerBits));
    case CpuPort::Cartridge: return _cartridge.read(address);
    default: return std::nullopt;
    }
}

std::optional<uint8_t> CpuIoMap::peekWithOpenBus(uint16_t address, uint8_t openBus) const {
    switch (cpuReadOwner(address)) {
    case CpuPort::PpuRegister: return _ppu.peekRegister(ppuRegisterIndex(address));
    case CpuPort::ApuStatus:
        return static_cast<uint8_t>((_apu.peekStatus() & ~apuStatusOpenBit) | (openBus & apuStatusOpenBit));
    case CpuPort::Controller:
        return static_cast<uint8_t>((_controllers.peek(address & 1u) & controllerBits) | (openBus & ~controllerBits));
    case CpuPort::Cartridge: return _cartridge.peek(address);
    default: return std::nullopt;
    }
}
} // namespace matnes
