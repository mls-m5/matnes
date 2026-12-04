#pragma once

#include "cartridge.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Discrete-logic and simple latch boards (nesdev "UxROM", "CNROM", "AxROM",
// "GxROM", "Color Dreams", "INES Mapper 034", "INES Mapper 071"): one latch
// written in $8000-$FFFF, no IRQ.
//
// - UxROM (2): 16 KiB at $8000, last bank fixed.
// - CNROM (3): 8 KiB CHR.
// - AxROM (7): 32 KiB PRG, one-screen CIRAM page from bit 4. A single 16 KiB
//   PRG bank is mirrored into both halves.
// - Color Dreams (11): PRG 32 KiB from bits 0-1, CHR 8 KiB from bits 4-7.
// - BNROM (34): 32 KiB PRG from the latch.
// - NINA-001 (34 with more than 8 KiB CHR, or NES 2.0 submapper 1): 8 KiB
//   work RAM; writes to $7FFD (PRG 32 KiB), $7FFE and $7FFF (CHR 4 KiB at
//   $0000 / $1000) also land in the RAM.
// - GxROM (66): PRG 32 KiB from bits 4-5, CHR 8 KiB from bits 0-1.
// - Camerica BF909x (71): $C000-$FFFF selects 16 KiB at $8000, last fixed;
//   a write to $9000-$9FFF (Fire Hawk's BF9097) switches to one-screen
//   mirroring with the page from bit 4.
//
// Bus conflicts (the latch sees value AND the ROM byte) only with NES 2.0
// submapper 2, as in Mesen. Bank numbers are reduced modulo the bank count.
class DiscreteMapper : public IMapper {
public:
    enum class Kind { Uxrom, Cnrom, Axrom, ColorDreams, Bnrom, Nina001, Gxrom, Camerica };
    DiscreteMapper(const cartrige::RomData &rom, Kind kind);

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
    void clockCpu() override {}
    bool clocksCpu() const override { return false; }
    bool irqPending() const override { return false; }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    Kind kind() const { return _kind; }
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
    bool _vertical = false; // Header mirroring.
    std::vector<uint8_t> _chrRam;
    std::vector<uint8_t> _prgRam; // NINA-001 only.
    uint8_t _latch = 0;
    std::array<uint8_t, 2> _chrLatch{0, 1}; // NINA-001 CHR 4 KiB registers.
    bool _oneScreenControl = false;         // Camerica after a $9000 write.
    uint8_t _page = 0;                      // One-screen CIRAM page.
    // Byte offsets: PRG at $8000 and $C000 (16 KiB windows), CHR 4 KiB halves.
    std::array<std::size_t, 2> _prgOffset{};
    std::array<std::size_t, 2> _chrOffset{};
};

// Mapper 34 is BNROM or NINA-001: NES 2.0 submapper 1 or more than 8 KiB of
// CHR means NINA-001.
DiscreteMapper::Kind mapper34Kind(const cartrige::RomData &rom);
} // namespace matnes
