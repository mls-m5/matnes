#pragma once

#include "cartridge.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Konami VRC2 / VRC4 (iNES 21, 22, 23, 25), nesdev "VRC2 and VRC4".
//
// The boards wire different CPU address lines to the chip's register
// select. Without an NES 2.0 submapper both wirings of a mapper number are
// accepted at once (they never collide in practice): 21 = A1|A6 and A2|A7,
// 22 = A1 and A0 (VRC2a, CHR banks shifted right by one), 23 = A0|A2 and
// A1|A3, 25 = A1|A3 and A0|A2.
// PRG: two switchable 8 KiB banks ($8000, $A000; VRC4 swap mode moves the
// first to $C000), the second-last bank at the other window, the last at
// $E000. CHR: eight 1 KiB banks from nibble pairs. Mirroring: VRC4's two
// bits (VRC2 games use bit 0 only). 8 KiB work RAM at $6000, always on.
// IRQ (VRC4): an 8-bit counter counting up from the latch, clocked every
// CPU cycle (cycle mode) or per scanline through a prescaler that drops by
// 3 each CPU cycle and adds 341 when it underflows; $FF -> reload and IRQ.
class Vrc24Mapper final : public IMapper {
public:
    static constexpr std::size_t prgBankSize = 8 * 1024;
    static constexpr std::size_t chrBankSize = 1024;

    Vrc24Mapper(const cartrige::RomData &rom, std::size_t prgRamSize = 8 * 1024);

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override { return peek(address); }
    std::optional<uint8_t> peek(uint16_t address) const override;
    bool mappingFollowsWrites() const override { return true; }
    std::span<uint8_t> workRam() override { return _prgRam; }
    const uint8_t *prgWindow(uint16_t address) const override {
        return reinterpret_cast<const uint8_t *>(_rom.progRomData.data()) + prgOffset((address >> 13) & 3u);
    }
    const uint8_t *chrWindow(uint16_t address) const override { return chrData() + chrOffset((address >> 10) & 7u); }
    std::optional<uint8_t> ppuRead(uint16_t address) override { return ppuPeek(address); }
    bool ppuWrite(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> ppuPeek(uint16_t address) const override;
    uint8_t ciramPage(uint16_t nametableAddress) const override;
    void clockCpu() override;
    bool irqPending() const override { return _irqPending; }
    const bool *irqLine() const override { return &_irqPending; }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    // Register index 0-3 within a $1000 block for a CPU address (wiring).
    unsigned registerSelect(uint16_t address) const;
    uint8_t irqCounter() const { return _counter; }

private:
    std::size_t prgOffset(unsigned window) const;
    std::size_t chrOffset(unsigned slot) const;
    void clockCounter();
    const uint8_t *chrData() const {
        return _chrRam.empty() ? reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) : _chrRam.data();
    }

    const cartrige::RomData &_rom;
    unsigned _mapper = 21;
    std::vector<uint8_t> _prgRam;
    std::vector<uint8_t> _chrRam;
    std::array<uint8_t, 2> _prg{};
    std::array<uint16_t, 8> _chr{};
    uint8_t _mirroring = 0; // 0 vertical, 1 horizontal, 2/3 one-screen.
    bool _swap = false;
    uint8_t _latch = 0;
    uint8_t _counter = 0;
    int16_t _prescaler = 341;
    bool _irqEnabled = false;
    bool _irqEnableAfterAck = false;
    bool _cycleMode = false;
    bool _irqPending = false;
};
} // namespace matnes
