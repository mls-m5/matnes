#pragma once

#include "cartridge.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Nintendo MMC2 (iNES 9, PxROM: Punch-Out!!) and MMC4 (10, FxROM), nesdev
// "MMC2" / "MMC4".
//
// PRG: $A000 selects 8 KiB at $8000 with the last three banks fixed (MMC2),
// or 16 KiB at $8000 with the last fixed (MMC4, which also has 8 KiB work
// RAM at $6000). CHR: two 4 KiB halves, each with two banks ($B000/$C000 for
// $0000, $D000/$E000 for $1000); a latch per half picks the $FD or $FE bank.
// The PPU's own fetches set the latches: reading $0FD8 / $0FE8 (MMC4: the
// ranges $0FD8-$0FDF / $0FE8-$0FEF) or $1FD8-$1FDF / $1FE8-$1FEF; the new
// bank applies from the next fetch. $F000 bit 0: mirroring (1 horizontal).
// Banks change on PPU reads, so the PPU does not cache CHR windows here
// (mappingFollowsWrites() is false); there is no IRQ, so deferred PPU dots
// stay exact.
class Mmc2Mapper final : public IMapper {
public:
    static constexpr std::size_t chrBankSize = 4 * 1024;

    Mmc2Mapper(const cartrige::RomData &rom, bool mmc4, std::size_t prgRamSize = 8 * 1024);

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override { return peek(address); }
    std::optional<uint8_t> peek(uint16_t address) const override;
    std::span<uint8_t> workRam() override { return _prgRam; }
    std::optional<uint8_t> ppuRead(uint16_t address) override;
    bool ppuWrite(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> ppuPeek(uint16_t address) const override;
    uint8_t ciramPage(uint16_t nametableAddress) const override {
        return nromCiramPage(nametableAddress, !_horizontal);
    }
    void clockCpu() override {}
    bool clocksCpu() const override { return false; }
    bool irqPending() const override { return false; }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    bool latch(unsigned half) const { return _latchFe[half & 1u]; } // true: $FE bank.

private:
    std::size_t chrOffset(unsigned half) const;
    const uint8_t *chrData() const {
        return _chrRam.empty() ? reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) : _chrRam.data();
    }

    const cartrige::RomData &_rom;
    bool _mmc4;
    std::vector<uint8_t> _prgRam;
    std::vector<uint8_t> _chrRam;
    uint8_t _prg = 0;
    std::array<uint8_t, 4> _chr{}; // $B000, $C000, $D000, $E000.
    std::array<bool, 2> _latchFe{true, true};
    bool _horizontal = false;
};
} // namespace matnes
