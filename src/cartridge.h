#pragma once

#include "board_profile.h"
#include "bus.h"
#include "state_io.h"
#include "loadnes.h"
#include <memory>
#include <string>

namespace matnes {
// CPU, PPU and timing contract shared by mapper implementations. The normal
// factory supports mapper 0 (NROM) and 69 (FME-7, src/mapper69.h).
class IMapper : public IBusComponent {
public:
    virtual std::optional<uint8_t> ppuRead(uint16_t address) = 0;
    virtual bool ppuWrite(uint16_t address, uint8_t value) = 0;
    virtual std::optional<uint8_t> ppuPeek(uint16_t address) const = 0;
    virtual uint8_t ciramPage(uint16_t nametableAddress) const = 0;
    virtual void clockCpu() = 0;
    virtual bool irqPending() const = 0;
    // ST1 savestates: banks, IRQ counter, PRG-RAM and CHR-RAM. Test doubles
    // without state keep the default, which refuses.
    virtual void saveState(StateWriter &) const { throw StateError("this mapper does not support savestates"); }
    virtual void loadState(StateReader &) { throw StateError("this mapper does not support savestates"); }
    // PI3 PPU fast path. True when banks and mirroring change only through
    // CPU writes and loadState, and CHR reads have no side effects; then the
    // PPU caches chrWindow() and ciramPage() until the Cartridge's
    // mapGeneration() changes. Default: every access goes to the mapper.
    virtual bool mappingFollowsWrites() const { return false; }
    // The 1 KiB CHR block that PPU reads of `address` ($0000-$1FFF) return.
    virtual const uint8_t *chrWindow(uint16_t) const { return nullptr; }
    // Mappers that watch the PPU address bus (MMC3's A12 IRQ clock): the PPU
    // reports every address it drives, dot by dot, to ppuAddress().
    virtual bool watchesPpuAddress() const { return false; }
    virtual void ppuAddress(uint16_t) {}
    // Expansion audio (Sunsoft 5B), on the APU mix scale; read once per CPU
    // cycle after clockCpu(). Boards without it return false / 0.
    virtual bool hasExpansionAudio() const { return false; }
    virtual float expansionAudio() const { return 0.0f; }
    // One-line, side-effect-free state summary for debugger panels.
    virtual std::string describeState() const { return {}; }
};

constexpr uint8_t nromCiramPage(uint16_t address, bool vertical) {
    const auto table = static_cast<uint8_t>((address >> 10) & 3u);
    return static_cast<uint8_t>(vertical ? (table & 1u) : (table >> 1));
}

class Cartridge : public IBusComponent {
public:
    // Selects the board profile from the header and known PRG+CHR hashes;
    // an unknown mapper 69 dump throws UnknownBoardError.
    explicit Cartridge(cartrige::RomData rom);
    // Manual profile for dumps that cannot be identified (CLI/web choice).
    Cartridge(cartrige::RomData rom, const ExplicitProfile &profile);
    // Explicit injection point for integration/test mappers, not auto-detection
    // or an implementation of otherwise unsupported mapper numbers.
    Cartridge(cartrige::RomData rom, std::unique_ptr<IMapper> mapper);
    Cartridge(const Cartridge &) = delete;
    Cartridge &operator=(const Cartridge &) = delete;
    Cartridge(Cartridge &&) = delete;
    Cartridge &operator=(Cartridge &&) = delete;

    const cartrige::RomData &rom() const { return _rom; }
    // Empty only for cartridges built with an injected test mapper.
    const std::optional<BoardProfile> &profile() const { return _profile; }
    bool write(uint16_t address, uint8_t value) override;
    std::optional<uint8_t> read(uint16_t address) override;
    std::optional<uint8_t> peek(uint16_t address) const override;
    std::optional<uint8_t> ppuRead(uint16_t address) { return _mapper->ppuRead(address); }
    bool ppuWrite(uint16_t address, uint8_t value) { return _mapper->ppuWrite(address, value); }
    std::optional<uint8_t> ppuPeek(uint16_t address) const { return _mapper->ppuPeek(address); }
    uint8_t ciramPage(uint16_t address) const { return _mapper->ciramPage(address); }
    bool mappingFollowsWrites() const { return _mapper->mappingFollowsWrites(); }
    bool watchesPpuAddress() const { return _mapper->watchesPpuAddress(); }
    void ppuAddress(uint16_t address) { _mapper->ppuAddress(address); }
    bool hasExpansionAudio() const { return _mapper->hasExpansionAudio(); }
    float expansionAudio() const { return _mapper->expansionAudio(); }
    const uint8_t *chrWindow(uint16_t address) const { return _mapper->chrWindow(address); }
    // Changes after every CPU write to the cartridge and every loadState.
    const uint32_t &mapGeneration() const { return _mapGeneration; }
    void clockCpu() { _mapper->clockCpu(); }
    bool irqPending() const { return _mapper->irqPending(); }
    void saveState(StateWriter &out) const { _mapper->saveState(out); }
    void loadState(StateReader &in) {
        ++_mapGeneration;
        _mapper->loadState(in);
    }
    std::string describeMapper() const { return _mapper->describeState(); }
private:
    Cartridge(cartrige::RomData rom, const std::optional<ExplicitProfile> &profile);
    cartrige::RomData _rom; // PRG and CHR stay here for the mapper's whole lifetime.
    std::optional<BoardProfile> _profile;
    std::unique_ptr<IMapper> _mapper;
    uint32_t _mapGeneration = 1;
};
} // namespace matnes
