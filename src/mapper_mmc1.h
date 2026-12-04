#pragma once

#include "cartridge.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Nintendo MMC1 (iNES mapper 1), MMC1B behaviour (nesdev "MMC1").
//
// CPU writes to $8000-$FFFF feed a 5-bit serial shift register, bit 0 first;
// the fifth write stores the value in the register chosen by address bits
// 13-14 (control, CHR bank 0, CHR bank 1, PRG bank). A write with bit 7 set
// clears the shift register and sets PRG mode 3. Of writes on consecutive
// CPU cycles (the double write of a read-modify-write instruction) only the
// first counts: clockCpu() counts cycles to tell.
//
// Board variants, from the ROM sizes alone:
// - SUROM (512 KiB PRG): CHR bank 0 bit 4 selects the 256 KiB PRG half.
// - SNROM-style (8 KiB CHR-RAM, at most 256 KiB PRG): CHR bank 0 bit 4 high
//   also disables the work RAM (as does PRG bank bit 4 on every MMC1B).
// - SOROM/SXROM: 16/32 KiB work RAM banked by CHR bank 0 bit 3 / bits 2-3.
// Bank numbers are reduced modulo the bank count; ROM is never copied.
class Mmc1Mapper final : public IMapper {
public:
    static constexpr std::size_t prgBankSize = 16 * 1024;
    static constexpr std::size_t chrBankSize = 4 * 1024;

    explicit Mmc1Mapper(const cartrige::RomData &rom, std::size_t prgRamSize = 8 * 1024);

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override { return peek(address); }
    std::optional<uint8_t> peek(uint16_t address) const override;
    bool mappingFollowsWrites() const override { return true; }
    std::span<uint8_t> workRam() override { return _prgRam; }
    const uint8_t *prgWindow(uint16_t address) const override {
        return reinterpret_cast<const uint8_t *>(_rom.progRomData.data()) + _prgOffset[(address >> 14) & 1u] + (address & 0x2000u);
    }
    const uint8_t *chrWindow(uint16_t address) const override {
        return chrData() + _chrOffset[(address >> 12) & 1u] + (address & 0x0c00u);
    }
    std::optional<uint8_t> ppuRead(uint16_t address) override { return ppuPeek(address); }
    bool ppuWrite(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> ppuPeek(uint16_t address) const override;
    uint8_t ciramPage(uint16_t nametableAddress) const override;
    void clockCpu() override { ++_cycle; }
    bool irqPending() const override { return false; }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    // Test/debug inspection; no side effects.
    uint8_t control() const { return _control; }
    uint8_t chrBank0() const { return _chr0; }
    uint8_t chrBank1() const { return _chr1; }
    uint8_t prgBank() const { return _prg; }
    bool ramEnabled() const;
    std::size_t ramOffset(uint16_t address) const;

private:
    void writeRegister(uint16_t address, uint8_t value);
    void updateBanks();
    const uint8_t *chrData() const {
        return _chrRam.empty() ? reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) : _chrRam.data();
    }

    const cartrige::RomData &_rom;
    std::vector<uint8_t> _prgRam;
    std::vector<uint8_t> _chrRam;
    std::size_t _prgBanks = 0; // 16 KiB units.
    std::size_t _chrBanks = 0; // 4 KiB units.

    uint8_t _shift = 0;
    uint8_t _shiftCount = 0;
    uint8_t _control = 0x0c; // Power-on: PRG mode 3 (last bank fixed at $C000).
    uint8_t _chr0 = 0;
    uint8_t _chr1 = 0;
    uint8_t _prg = 0;
    uint64_t _cycle = 0;
    uint64_t _lastWriteCycle = ~uint64_t{0} - 1; // No earlier write.

    std::array<std::size_t, 2> _prgOffset{}; // $8000 and $C000.
    std::array<std::size_t, 2> _chrOffset{}; // $0000 and $1000.
};
} // namespace matnes
