#pragma once

#include "board_profile.h"
#include "bus.h"
#include "state_io.h"
#include "loadnes.h"
#include <memory>
#include <span>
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
    // PI3: per-cycle shortcuts. A mapper whose clockCpu() does nothing says
    // so; one whose IRQ line is a plain member exposes it, so the machine
    // loop reads it without a call. Defaults keep the calls.
    virtual bool clocksCpu() const { return true; }
    virtual const bool *irqLine() const { return nullptr; }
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
    // The 8 KiB PRG-ROM block that CPU reads at `address` ($8000-$FFFF)
    // return, when such reads are plain ROM; nullptr otherwise. Re-asked
    // after every CPU write to the cartridge and every loadState.
    virtual const uint8_t *prgWindow(uint16_t) const { return nullptr; }
    // Mappers that watch the PPU address bus (MMC3's A12 IRQ clock): the PPU
    // reports every address it drives, dot by dot, to ppuAddress().
    virtual bool watchesPpuAddress() const { return false; }
    virtual void ppuAddress(uint16_t) {}
    // Mapper-supplied nametables (MMC5 ExRAM and fill mode): PPU accesses to
    // $2000-$2FFF ask the mapper first; nothing / false means CIRAM through
    // ciramPage(). nametableRead has no side effects.
    virtual bool mapsNametables() const { return false; }
    virtual std::optional<uint8_t> nametableRead(uint16_t) const { return std::nullopt; }
    virtual bool nametableWrite(uint16_t, uint8_t) { return false; }
    // For watching mappers: the PPU brackets its sprite pattern fetches.
    virtual void ppuSpriteFetch(bool) {}
    // CPU writes to the PPU registers ($2000-$2007 mirrors), seen on the bus
    // by mappers that snoop them (MMC5 reads PPUCTRL/PPUMASK). Index 0-7.
    virtual void ppuRegisterWrite(uint8_t, uint8_t) {}
    // The board's work RAM at $6000 (all of it, banked or not), for battery
    // saves; empty when there is none.
    virtual std::span<uint8_t> workRam() { return {}; }
    // Expansion audio (Sunsoft 5B), on the APU mix scale; read once per CPU
    // cycle after clockCpu(). Boards without it return false / 0.
    virtual bool hasExpansionAudio() const { return false; }
    virtual float expansionAudio() const { return 0.0f; }
    // One-line, side-effect-free state summary for debugger panels.
    virtual std::string describeState() const { return {}; }
};

// CHR-RAM for a board without CHR-ROM: the NES 2.0 header's size (volatile
// plus battery-backed, 8 KiB-512 KiB), otherwise 8 KiB.
inline std::size_t chrRamBytes(const cartrige::RomData &rom) {
    if (!rom.charRomData.empty()) return 0;
    if (rom.header.isNes2()) {
        const std::size_t size = rom.header.chrRamSize() + rom.header.chrNvramSize();
        if (size >= 8 * 1024 && size <= 512 * 1024) return size;
    }
    return 8 * 1024;
}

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
    bool mapsNametables() const { return _mapper->mapsNametables(); }
    std::optional<uint8_t> nametableRead(uint16_t address) const { return _mapper->nametableRead(address); }
    bool nametableWrite(uint16_t address, uint8_t value) { return _mapper->nametableWrite(address, value); }
    void ppuSpriteFetch(bool active) { _mapper->ppuSpriteFetch(active); }
    void ppuRegisterWrite(uint8_t index, uint8_t value) { _mapper->ppuRegisterWrite(index, value); }
    void ppuAddress(uint16_t address) { _mapper->ppuAddress(address); }
    bool hasExpansionAudio() const { return _mapper->hasExpansionAudio(); }
    float expansionAudio() const { return _mapper->expansionAudio(); }
    const uint8_t *chrWindow(uint16_t address) const { return _mapper->chrWindow(address); }
    const uint8_t *prgWindow(uint16_t address) const { return _mapper->prgWindow(address); }
    // Changes after every CPU write to the cartridge and every loadState.
    const uint32_t &mapGeneration() const { return _mapGeneration; }
    void clockCpu() {
        if (_clocksCpu) _mapper->clockCpu();
    }
    bool irqPending() const { return _irqLine ? *_irqLine : _mapper->irqPending(); }
    void saveState(StateWriter &out) const { _mapper->saveState(out); }
    void loadState(StateReader &in) {
        ++_mapGeneration;
        _mapper->loadState(in);
        ++_ramWrites; // The state may hold other RAM contents than the .sav.
    }
    std::string describeMapper() const { return _mapper->describeState(); }

    // Battery-backed work RAM (profile.battery and RAM present), for .sav
    // files. Dirty after any CPU write to $6000-$7FFF since markSaved().
    bool hasBatteryRam() const { return _profile && _profile->battery && !_mapper->workRam().empty(); }
    std::span<const uint8_t> batteryRam() const {
        return hasBatteryRam() ? std::span<const uint8_t>(_mapper->workRam()) : std::span<const uint8_t>{};
    }
    std::span<uint8_t> mutableWorkRam() { return _mapper->workRam(); }
    bool batteryRamDirty() const { return hasBatteryRam() && _ramWrites != _ramWritesSaved; }
    void markBatteryRamSaved() { _ramWritesSaved = _ramWrites; }
    // Copies a save file into the RAM; false (nothing changed) if the size differs.
    bool loadBatteryRam(std::span<const uint8_t> bytes);
private:
    Cartridge(cartrige::RomData rom, const std::optional<ExplicitProfile> &profile);
    cartrige::RomData _rom; // PRG and CHR stay here for the mapper's whole lifetime.
    std::optional<BoardProfile> _profile;
    std::unique_ptr<IMapper> _mapper;
    void cacheMapperShortcuts() {
        _clocksCpu = _mapper->clocksCpu();
        _irqLine = _mapper->irqLine();
    }
    bool _clocksCpu = true;
    const bool *_irqLine = nullptr;
    uint32_t _mapGeneration = 1;
    uint64_t _ramWrites = 0;      // CPU writes to $6000-$7FFF.
    uint64_t _ramWritesSaved = 0;
};
} // namespace matnes
