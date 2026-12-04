#pragma once

#include "cartridge.h"
#include "sunsoft5b.h"
#include <memory>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace matnes {
// Sunsoft FME-7 (iNES mapper 69) without 5B audio. The board profile
// (src/board_profile.h) decides that a mapper 69 cartridge is an FME-7.
//
// Bank switches only recompute byte offsets into the cartridge's PRG/CHR data;
// ROM is never copied. Bank numbers are reduced modulo the bank count, so no
// register value can index outside the ROM (equal to masking for 2^n sizes).
//
// IRQ timing: clockCpu() runs once per CPU cycle after that cycle's bus access
// (see docs/machine-clock.md). A write to command D therefore takes effect for
// the clock of the same machine cycle. When counting is enabled the 16-bit
// counter decrements every clock; the 0000->FFFF underflow raises the IRQ
// level if IRQs are enabled. The level stays high until any write to D.
class Fme7Mapper final : public IMapper {
public:
    static constexpr std::size_t prgBankSize = 8 * 1024;
    static constexpr std::size_t chrBankSize = 1024;
    static constexpr std::size_t prgRamBankSize = 8 * 1024;

    // prgRamSize comes from the board profile: 0 or whole 8 KiB banks
    // (Batman's NES-BTR has 8 KiB, Mr. Gimmick's NES-JLROM none). Battery
    // saves go through Cartridge::batteryRam().
    // sunsoft5b: the 5B variant, with the PSG at $C000/$E000 (sunsoft5b.h).
    explicit Fme7Mapper(const cartrige::RomData &rom, std::size_t prgRamSize = 8 * 1024, bool sunsoft5b = false);

    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override { return peek(address); }
    std::optional<uint8_t> peek(uint16_t address) const override;
    bool mappingFollowsWrites() const override { return true; }
    std::span<uint8_t> workRam() override { return _prgRam; }
    const uint8_t *prgWindow(uint16_t address) const override {
        return reinterpret_cast<const uint8_t *>(_rom.progRomData.data()) + _prgOffset[((address - 0x8000u) >> 13) & 3u];
    }
    const uint8_t *chrWindow(uint16_t address) const override {
        const auto offset = _chrOffset[(address >> 10) & 7u];
        if (_chrIsRam) return _chrRam.data() + offset;
        return reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) + offset;
    }
    std::optional<uint8_t> ppuRead(uint16_t address) override { return ppuPeek(address); }
    bool ppuWrite(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> ppuPeek(uint16_t address) const override;
    uint8_t ciramPage(uint16_t nametableAddress) const override;
    void clockCpu() override;
    bool irqPending() const override { return _irqPending; }
    const bool *irqLine() const override { return &_irqPending; }
    bool hasExpansionAudio() const override { return _audio != nullptr; }
    float expansionAudio() const override { return _audio ? _audio->output() : 0.0f; }
    const Sunsoft5bAudio *audio() const { return _audio.get(); }
    void saveState(StateWriter &out) const override;
    void loadState(StateReader &in) override;
    std::string describeState() const override;

    // Test/debug inspection; no side effects.
    uint16_t irqCounter() const { return _counter; }
    bool counterEnabled() const { return _counterEnabled; }
    bool irqEnabled() const { return _irqEnabled; }
    std::size_t prgBankCount() const { return _prgBanks; }
    std::size_t chrBankCount() const { return _chrBanks; }

private:
    void writeParameter(uint8_t value);

    const cartrige::RomData &_rom;
    std::size_t _prgBanks = 0;
    std::size_t _chrBanks = 0;
    bool _chrIsRam = false;
    std::vector<uint8_t> _chrRam;
    std::vector<uint8_t> _prgRam;
    std::size_t _lowRamOffset = 0; // $6000 RAM bank offset (command 8, bit 6 = 1)

    uint8_t _command = 0;
    // Byte offsets for $8000, $A000, $C000, $E000 and for the eight CHR slots.
    std::array<std::size_t, 4> _prgOffset{};
    std::array<std::size_t, 8> _chrOffset{};
    std::size_t _lowPrgOffset = 0; // $6000 ROM bank offset (command 8, bit 6 = 0)
    bool _lowIsRam = false;
    bool _ramEnabled = false;
    uint8_t _mirroring = 0;

    uint16_t _counter = 0;
    bool _counterEnabled = false;
    bool _irqEnabled = false;
    bool _irqPending = false;
    std::unique_ptr<Sunsoft5bAudio> _audio; // Sunsoft 5B only.
};
} // namespace matnes
