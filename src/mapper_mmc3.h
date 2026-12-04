#pragma once

#include "cartridge.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Nintendo MMC3 (iNES mapper 4, TxROM), nesdev "MMC3".
//
// Banking: $8000/$8001 select and load R0-R7; PRG mode (bit 6) swaps $8000
// and $C000, CHR inversion (bit 7) swaps the 2 KiB and 1 KiB halves. $A000
// sets mirroring. The work RAM protect bits of $A001 are ignored, as nesdev
// recommends for mapper 4 (MMC6 boards share the number); RAM is always on.
//
// Scanline IRQ: the counter is clocked by rising edges of PPU address line
// A12, filtered like the chip: a rise counts only after A12 was low for at
// least three CPU cycles (M2 falls), so the short lows between sprite
// pattern fetches do not count. The PPU reports every address it drives
// (ppuAddress); NesPpu runs dot by dot for such mappers. On a clock the
// counter reloads from the latch when it is 0 or a reload was requested
// ($C001), else decrements; reaching 0 with IRQs enabled raises the IRQ
// (MMC3C/Sharp behaviour). $E000 disables and acknowledges.
class Mmc3Mapper final : public IMapper {
public:
    static constexpr std::size_t prgBankSize = 8 * 1024;
    static constexpr std::size_t chrBankSize = 1024;
    static constexpr unsigned a12FilterCycles = 3;

    explicit Mmc3Mapper(const cartrige::RomData &rom, std::size_t prgRamSize = 8 * 1024);

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override { return peek(address); }
    std::optional<uint8_t> peek(uint16_t address) const override;
    bool mappingFollowsWrites() const override { return true; }
    std::span<uint8_t> workRam() override { return _prgRam; }
    const uint8_t *prgWindow(uint16_t address) const override {
        return reinterpret_cast<const uint8_t *>(_rom.progRomData.data()) + _prgOffset[(address >> 13) & 3u];
    }
    const uint8_t *chrWindow(uint16_t address) const override { return chrData() + _chrOffset[(address >> 10) & 7u]; }
    bool watchesPpuAddress() const override { return true; }
    void ppuAddress(uint16_t address) override;
    std::optional<uint8_t> ppuRead(uint16_t address) override { return ppuPeek(address); }
    bool ppuWrite(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> ppuPeek(uint16_t address) const override;
    uint8_t ciramPage(uint16_t nametableAddress) const override;
    void clockCpu() override {
        if (!_a12High && _a12LowCycles < a12FilterCycles) ++_a12LowCycles;
    }
    bool irqPending() const override { return _irqPending; }
    const bool *irqLine() const override { return &_irqPending; }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    // Test/debug inspection; no side effects.
    uint8_t irqCounter() const { return _counter; }
    uint8_t irqLatch() const { return _latch; }
    bool irqEnabled() const { return _irqEnabled; }
    uint8_t bankRegister(unsigned index) const { return _registers[index & 7u]; }

private:
    void updateBanks();
    void clockCounter();
    const uint8_t *chrData() const {
        return _chrRam.empty() ? reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) : _chrRam.data();
    }

    const cartrige::RomData &_rom;
    std::vector<uint8_t> _prgRam;
    std::vector<uint8_t> _chrRam;
    std::size_t _prgBanks = 0; // 8 KiB units.
    std::size_t _chrBanks = 0; // 1 KiB units.

    uint8_t _bankSelect = 0;
    std::array<uint8_t, 8> _registers{0, 2, 4, 5, 6, 7, 0, 1};
    bool _horizontal = false;
    uint8_t _ramProtect = 0; // Stored for savestates and the debugger only.

    uint8_t _latch = 0;
    uint8_t _counter = 0;
    bool _reload = false;
    bool _irqEnabled = false;
    bool _irqPending = false;
    bool _a12High = false;
    uint8_t _a12LowCycles = 0;

    std::array<std::size_t, 4> _prgOffset{};
    std::array<std::size_t, 8> _chrOffset{};
};
} // namespace matnes
