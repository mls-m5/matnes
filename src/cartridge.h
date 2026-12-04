#pragma once

#include "bus.h"
#include "loadnes.h"
#include <memory>

namespace matnes {
// CPU, PPU and timing contract shared by mapper implementations. Mapper 69
// will implement this interface later; the normal factory currently supports 0.
class IMapper : public IBusComponent {
public:
    virtual std::optional<uint8_t> ppuRead(uint16_t address) = 0;
    virtual bool ppuWrite(uint16_t address, uint8_t value) = 0;
    virtual std::optional<uint8_t> ppuPeek(uint16_t address) const = 0;
    virtual uint8_t ciramPage(uint16_t nametableAddress) const = 0;
    virtual void clockCpu() = 0;
    virtual bool irqPending() const = 0;
};

constexpr uint8_t nromCiramPage(uint16_t address, bool vertical) {
    const auto table = static_cast<uint8_t>((address >> 10) & 3u);
    return static_cast<uint8_t>(vertical ? (table & 1u) : (table >> 1));
}

class Cartridge : public IBusComponent {
public:
    explicit Cartridge(cartrige::RomData rom);
    // Explicit injection point for integration/test mappers, not auto-detection
    // or an implementation of otherwise unsupported mapper numbers.
    Cartridge(cartrige::RomData rom, std::unique_ptr<IMapper> mapper);
    Cartridge(const Cartridge &) = delete;
    Cartridge &operator=(const Cartridge &) = delete;
    Cartridge(Cartridge &&) = delete;
    Cartridge &operator=(Cartridge &&) = delete;

    const cartrige::RomData &rom() const { return _rom; }
    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override;
    std::optional<uint8_t> peek(uint16_t address) const override;
    std::optional<uint8_t> ppuRead(uint16_t address) { return _mapper->ppuRead(address); }
    bool ppuWrite(uint16_t address, uint8_t value) { return _mapper->ppuWrite(address, value); }
    std::optional<uint8_t> ppuPeek(uint16_t address) const { return _mapper->ppuPeek(address); }
    uint8_t ciramPage(uint16_t address) const { return _mapper->ciramPage(address); }
    void clockCpu() { _mapper->clockCpu(); }
    bool irqPending() const { return _mapper->irqPending(); }
private:
    cartrige::RomData _rom; // PRG and CHR stay here for the mapper's whole lifetime.
    std::unique_ptr<IMapper> _mapper;
};
} // namespace matnes
