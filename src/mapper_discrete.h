#pragma once

#include "cartridge.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Discrete-logic boards: one latch written anywhere in $8000-$FFFF, no work
// RAM, no IRQ (nesdev "UxROM", "CNROM", "AxROM").
//
// Bus conflicts: the ROM drives the data bus during the write, so the latch
// sees value AND the ROM byte at that address. As in Mesen, only NES 2.0
// submapper 2 declares them; otherwise (submapper 0 or 1) the value is used
// as written. Bank numbers are reduced modulo the bank count.
class DiscreteMapper : public IMapper {
public:
    enum class Kind { Uxrom, Cnrom, Axrom };
    DiscreteMapper(const cartrige::RomData &rom, Kind kind);

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override { return peek(address); }
    std::optional<uint8_t> peek(uint16_t address) const override;
    bool mappingFollowsWrites() const override { return true; }
    const uint8_t *chrWindow(uint16_t address) const override { return chrData() + _chrOffset + (address & 0x1c00u); }
    std::optional<uint8_t> ppuRead(uint16_t address) override { return ppuPeek(address); }
    bool ppuWrite(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> ppuPeek(uint16_t address) const override;
    uint8_t ciramPage(uint16_t nametableAddress) const override;
    void clockCpu() override {}
    bool irqPending() const override { return false; }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    uint8_t latch() const { return _latch; }
    bool busConflicts() const { return _busConflicts; }

private:
    void apply();
    const uint8_t *chrData() const {
        return _chrRam.empty() ? reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) : _chrRam.data();
    }

    const cartrige::RomData &_rom;
    Kind _kind;
    bool _busConflicts = false;
    bool _vertical = false; // Header mirroring (UxROM, CNROM).
    std::vector<uint8_t> _chrRam;
    uint8_t _latch = 0;
    // Byte offsets: PRG at $8000 and $C000 (16 KiB windows), CHR 8 KiB.
    std::array<std::size_t, 2> _prgOffset{};
    std::size_t _chrOffset = 0;
    uint8_t _page = 0; // AxROM one-screen CIRAM page.
};
} // namespace matnes
