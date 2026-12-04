#pragma once

#include "cartridge.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Nintendo MMC5 (iNES 5, ExROM), basic feature set (nesdev "MMC5"):
// - PRG modes 0-3 ($5100) with ROM/RAM banks ($5113-$5117), work RAM up to
//   64 KiB in 8 KiB banks, write protect ($5102 = 2 and $5103 = 1 to write).
// - CHR modes 0-3 ($5101), the A set $5120-$5127 and B set $5128-$512B with
//   upper bits from $5130. With 8x16 sprites (snooped from $2000) sprites
//   use A and the background B; otherwise the most recently written set
//   applies outside rendering and A during it.
// - Nametable mapping ($5105): CIRAM page 0/1, ExRAM or fill mode
//   ($5106 tile, $5107 attribute). ExRAM ($5C00-$5FFF) modes 0-3 ($5104):
//   in modes 0/1 CPU writes outside rendering store 0; modes 2/3 readable.
// - Scanline IRQ ($5203 compare, $5204 enable/status): a new scanline is
//   seen when the PPU reads the same nametable address three times in a row
//   (dummy fetches at dots 337 and 339 plus the first fetch); the frame
//   ends after three CPU cycles without PPU reads. Reading $5204 acks.
// - Multiplier ($5205 * $5206).
// Not modelled: extended attributes (ExRAM mode 1 tile banks), the
// vertical split ($5200-$5202), MMC5 audio and the $FFFA in-frame reset.
class Mmc5Mapper final : public IMapper {
public:
    Mmc5Mapper(const cartrige::RomData &rom, std::size_t prgRamSize = 64 * 1024);

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override;
    std::optional<uint8_t> peek(uint16_t address) const override;
    std::span<uint8_t> workRam() override { return _prgRam; }
    std::optional<uint8_t> ppuRead(uint16_t address) override { return ppuPeek(address); }
    bool ppuWrite(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> ppuPeek(uint16_t address) const override;
    uint8_t ciramPage(uint16_t nametableAddress) const override;
    bool mapsNametables() const override { return true; }
    std::optional<uint8_t> nametableRead(uint16_t address) const override;
    bool nametableWrite(uint16_t address, uint8_t value) override;
    bool watchesPpuAddress() const override { return true; }
    void ppuAddress(uint16_t address) override;
    void ppuSpriteFetch(bool active) override { _spriteFetch = active; }
    void ppuRegisterWrite(uint8_t index, uint8_t value) override;
    void clockCpu() override;
    bool irqPending() const override { return _irqPending && _irqEnabled; }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    bool inFrame() const { return _inFrame; }
    uint8_t scanline() const { return _scanline; }

private:
    struct Window {
        bool ram = false;
        std::size_t offset = 0;
    };
    Window prgWindow(uint16_t address) const;
    std::size_t chrOffset(uint16_t address) const;
    bool ramWritable() const { return _ramProtect[0] == 2 && _ramProtect[1] == 1; }
    bool renderingActive() const { return _inFrame && (_ppuMask & 0x18u) != 0; }
    const uint8_t *chrData() const {
        return _chrRam.empty() ? reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) : _chrRam.data();
    }

    const cartrige::RomData &_rom;
    std::vector<uint8_t> _prgRam;
    std::vector<uint8_t> _chrRam;
    std::array<uint8_t, 1024> _exram{};

    uint8_t _prgMode = 3;
    uint8_t _chrMode = 3;
    std::array<uint8_t, 2> _ramProtect{};
    uint8_t _exramMode = 0;
    uint8_t _ntMapping = 0;
    uint8_t _fillTile = 0;
    uint8_t _fillAttribute = 0;
    std::array<uint8_t, 5> _prg{0, 0, 0, 0, 0xff}; // $5113-$5117.
    std::array<uint16_t, 12> _chr{};                // $5120-$512B with upper bits.
    uint8_t _chrUpper = 0;
    bool _lastSetB = false;
    uint8_t _ppuCtrl = 0;
    uint8_t _ppuMask = 0;
    bool _spriteFetch = false;

    uint8_t _irqCompare = 0;
    bool _irqEnabled = false;
    bool _irqPending = false;
    bool _inFrame = false;
    uint8_t _scanline = 0;
    uint16_t _lastNametable = 0;
    uint8_t _nametableMatches = 0;
    uint8_t _idleCycles = 0;
    uint8_t _multiplicand = 0xff;
    uint8_t _multiplier = 0xff;
};
} // namespace matnes
