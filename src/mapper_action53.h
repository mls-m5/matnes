#pragma once

#include "cartridge.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Mapper 28, Action 53 (nesdev "Action 53 mapper"): the homebrew multicart
// board that can act as NROM, CNROM-like CHR-RAM banking, UNROM, AOROM or
// BNROM per game.
//
// - $5000-$5FFF selects a register with value & $81; $8000-$FFFF writes it.
// - $00 CHR: bits 0-1 choose 8 KiB of the 32 KiB CHR-RAM. $00 and $01: in a
//   one-screen mirroring mode, bit 4 also sets the CIRAM page (AOROM games).
// - $01 inner PRG bank (bits 0-3).
// - $80 mode: bits 0-1 mirroring (0 one-screen A, 1 one-screen B, 2
//   vertical, 3 horizontal), bits 2-3 PRG mode (0/1: 32 KiB, 2: $8000 fixed
//   and $C000 switched, 3: $8000 switched and $C000 fixed), bits 4-5 game
//   size (32, 64, 128 or 256 KiB).
// - $81 outer PRG bank in 32 KiB units; $FF at power-on, so the last 32 KiB
//   (with the reset vector) is mapped.
//
// PRG A14 and up for a CPU access at $8000-$FFFF (in 16 KiB units):
//   inner = 32 KiB mode:  inner bank << 1 | A14
//           fixed half:   outer << 1 | A14
//           other half:   inner bank
//   mask  = (2 << game size) - 1
//   bank  = (outer << 1 & ~mask) | (inner & mask), reduced modulo the ROM.
class Action53Mapper : public IMapper {
public:
    explicit Action53Mapper(const cartrige::RomData &rom);

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override { return peek(address); }
    std::optional<uint8_t> peek(uint16_t address) const override;
    bool mappingFollowsWrites() const override { return true; }
    const uint8_t *prgWindow(uint16_t address) const override {
        return reinterpret_cast<const uint8_t *>(_rom.progRomData.data()) + _prgOffset[(address >> 14) & 1u] + (address & 0x2000u);
    }
    const uint8_t *chrWindow(uint16_t address) const override {
        return chrData() + _chrOffset + (address & 0x1c00u);
    }
    std::optional<uint8_t> ppuRead(uint16_t address) override { return ppuPeek(address); }
    bool ppuWrite(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> ppuPeek(uint16_t address) const override;
    uint8_t ciramPage(uint16_t nametableAddress) const override;
    void clockCpu() override {}
    bool clocksCpu() const override { return false; }
    bool irqPending() const override { return false; }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    // Register file, for tests: CHR, inner, mode, outer; the selected index.
    const std::array<uint8_t, 4> &registers() const { return _regs; }

private:
    void apply();
    const uint8_t *chrData() const {
        return _chrRam.empty() ? reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) : _chrRam.data();
    }

    const cartrige::RomData &_rom;
    std::vector<uint8_t> _chrRam;
    std::array<uint8_t, 4> _regs{0, 0, 0, 0xff}; // $00 CHR, $01 inner, $80 mode, $81 outer.
    uint8_t _select = 0;                         // Index into _regs.
    std::array<std::size_t, 2> _prgOffset{};    // $8000 and $C000.
    std::size_t _chrOffset = 0;
};
} // namespace matnes
