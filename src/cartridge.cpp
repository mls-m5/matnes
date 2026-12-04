#include "cartridge.h"
#include "mapper69.h"
#include "mapper_action53.h"
#include "mapper_discrete.h"
#include "mapper_mmc1.h"
#include "mapper_mmc2.h"
#include "mapper_mmc3.h"
#include "mapper_mmc5.h"
#include "mapper_vrc24.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace matnes {
namespace {
class NromMapper final : public IMapper {
public:
    explicit NromMapper(const cartrige::RomData &rom) : _rom(rom) {
        const auto prg = _rom.progRomData.size();
        if (prg != cartrige::romUnits && prg != 2 * cartrige::romUnits && prg != 3 * cartrige::romUnits) {
            throw std::runtime_error("NROM requires 16, 32 or 48 KiB (NROM-368) of PRG data");
        }
        _nrom368 = prg == 3 * cartrige::romUnits;
        if (!_rom.charRomData.empty() && _rom.charRomData.size() != cartrige::chRomUnits) {
            throw std::runtime_error("NROM requires zero or 8 KiB of CHR data");
        }
        if (!_rom.trainerData.empty()) throw std::runtime_error("NROM trainers are not supported yet");
        if ((_rom.header.flags6 & 0x08u) != 0) throw std::runtime_error("NROM four-screen boards are not supported yet");
    }
    bool write(uint16_t address, uint8_t value) override {
        if (_nrom368) return address >= nrom368Start; // All ROM: writes are ignored.
        if (address >= 0x6000 && address < 0x8000) {
            _prgRam[address - 0x6000] = value;
            return true;
        }
        return address >= 0x8000;
    }
    std::optional<uint8_t> read(uint16_t address) override { return peek(address); }
    std::optional<uint8_t> peek(uint16_t address) const override {
        // NROM-368: 48 KiB at $4000-$FFFF, of which $4800-$FFFF is visible.
        if (_nrom368) {
            if (address < nrom368Start) return std::nullopt;
            return static_cast<uint8_t>(_rom.progRomData[address - 0x4000u]);
        }
        if (address >= 0x6000 && address < 0x8000) return _prgRam[address - 0x6000];
        if (address < 0x8000) return std::nullopt;
        return static_cast<uint8_t>(_rom.progRomData[(address - 0x8000) % _rom.progRomData.size()]);
    }
    std::optional<uint8_t> ppuRead(uint16_t address) override { return ppuPeek(address); }
    std::span<uint8_t> workRam() override { return _prgRam; }
    bool mappingFollowsWrites() const override { return true; }
    bool clocksCpu() const override { return false; }
    const uint8_t *prgWindow(uint16_t address) const override {
        const auto *prg = reinterpret_cast<const uint8_t *>(_rom.progRomData.data());
        if (_nrom368) return prg + ((address - 0x4000u) & 0xe000u);
        return prg + ((address - 0x8000u) & 0x6000u) % _rom.progRomData.size();
    }
    const uint8_t *chrWindow(uint16_t address) const override {
        const auto offset = static_cast<std::size_t>(address & 0x1c00u);
        if (_rom.charRomData.empty()) return _chrRam.data() + offset;
        return reinterpret_cast<const uint8_t *>(_rom.charRomData.data()) + offset;
    }
    std::optional<uint8_t> ppuPeek(uint16_t address) const override {
        if (address >= 0x2000) return std::nullopt;
        if (_rom.charRomData.empty()) return _chrRam[address];
        return static_cast<uint8_t>(_rom.charRomData[address]);
    }
    bool ppuWrite(uint16_t address, uint8_t value) override {
        if (address >= 0x2000) return false;
        if (_rom.charRomData.empty()) _chrRam[address] = value;
        return true; // Writes to mapped CHR-ROM are acknowledged but ignored.
    }
    uint8_t ciramPage(uint16_t address) const override {
        return nromCiramPage(address, (_rom.header.flags6 & 1u) != 0);
    }
    void clockCpu() override {} // NROM has no clocked mapper registers.
    bool irqPending() const override { return false; }
    void saveState(StateWriter &out) const override {
        out.bytes(_prgRam);
        out.bytes(_chrRam);
    }
    void loadState(StateReader &in) override {
        in.bytes(_prgRam);
        in.bytes(_chrRam);
    }
    std::string describeState() const override {
        return std::string("NROM-") + (_nrom368 ? "368" : _rom.progRomData.size() > cartrige::romUnits ? "256" : "128") +
               (_rom.charRomData.empty() ? " CHR-RAM" : " CHR-ROM") +
               ((_rom.header.flags6 & 1u) ? " CIRAM vertical [0,1,0,1]" : " CIRAM horizontal [0,0,1,1]");
    }
private:
    static constexpr uint16_t nrom368Start = 0x4800;
    const cartrige::RomData &_rom;
    bool _nrom368 = false;
    // Preserve the existing diagnostic board's 8 KiB work RAM (never battery-backed).
    std::array<uint8_t, 8192> _prgRam{};
    std::array<uint8_t, 8192> _chrRam{};
};
}

Cartridge::Cartridge(cartrige::RomData rom) : Cartridge(std::move(rom), std::optional<ExplicitProfile>{}) {}
Cartridge::Cartridge(cartrige::RomData rom, const ExplicitProfile &profile)
    : Cartridge(std::move(rom), std::optional<ExplicitProfile>{profile}) {}
Cartridge::Cartridge(cartrige::RomData rom, const std::optional<ExplicitProfile> &profile)
    : _rom(std::move(rom)), _profile(selectBoardProfile(_rom, profile)) {
    switch (_profile->type) {
    case BoardType::Nrom: _mapper = std::make_unique<NromMapper>(_rom); break;
    case BoardType::Fme7: _mapper = std::make_unique<Fme7Mapper>(_rom, _profile->prgRamSize); break;
    case BoardType::Mmc1: _mapper = std::make_unique<Mmc1Mapper>(_rom, _profile->prgRamSize); break;
    case BoardType::Uxrom: _mapper = std::make_unique<DiscreteMapper>(_rom, DiscreteMapper::Kind::Uxrom); break;
    case BoardType::Cnrom: _mapper = std::make_unique<DiscreteMapper>(_rom, DiscreteMapper::Kind::Cnrom); break;
    case BoardType::Axrom: _mapper = std::make_unique<DiscreteMapper>(_rom, DiscreteMapper::Kind::Axrom); break;
    case BoardType::Mmc3: _mapper = std::make_unique<Mmc3Mapper>(_rom, _profile->prgRamSize); break;
    case BoardType::Mmc2: _mapper = std::make_unique<Mmc2Mapper>(_rom, false, 0); break;
    case BoardType::Mmc4: _mapper = std::make_unique<Mmc2Mapper>(_rom, true, _profile->prgRamSize); break;
    case BoardType::ColorDreams:
        _mapper = std::make_unique<DiscreteMapper>(_rom, DiscreteMapper::Kind::ColorDreams);
        break;
    case BoardType::Mapper34: _mapper = std::make_unique<DiscreteMapper>(_rom, mapper34Kind(_rom)); break;
    case BoardType::Gxrom: _mapper = std::make_unique<DiscreteMapper>(_rom, DiscreteMapper::Kind::Gxrom); break;
    case BoardType::Camerica: _mapper = std::make_unique<DiscreteMapper>(_rom, DiscreteMapper::Kind::Camerica); break;
    case BoardType::Mmc5: _mapper = std::make_unique<Mmc5Mapper>(_rom, _profile->prgRamSize); break;
    case BoardType::Vrc24: _mapper = std::make_unique<Vrc24Mapper>(_rom, _profile->prgRamSize); break;
    case BoardType::Sunsoft5b: _mapper = std::make_unique<Fme7Mapper>(_rom, _profile->prgRamSize, true); break;
    case BoardType::Action53: _mapper = std::make_unique<Action53Mapper>(_rom); break;
    }
    cacheMapperShortcuts();
}
Cartridge::Cartridge(cartrige::RomData rom, std::unique_ptr<IMapper> mapper)
    : _rom(std::move(rom)), _mapper(std::move(mapper)) {
    if (!_mapper) throw std::invalid_argument("Cartridge requires a mapper");
    cacheMapperShortcuts();
}
bool Cartridge::loadBatteryRam(std::span<const uint8_t> bytes) {
    if (!hasBatteryRam()) return false;
    const auto ram = _mapper->workRam();
    if (bytes.size() != ram.size()) return false;
    std::copy(bytes.begin(), bytes.end(), ram.begin());
    _ramWritesSaved = _ramWrites;
    return true;
}

bool Cartridge::write(uint16_t address, uint8_t value) {
    ++_mapGeneration;
    if (address >= 0x6000 && address < 0x8000) ++_ramWrites;
    return _mapper->write(address, value);
}
std::optional<uint8_t> Cartridge::read(uint16_t address) { return _mapper->read(address); }
std::optional<uint8_t> Cartridge::peek(uint16_t address) const { return _mapper->peek(address); }
} // namespace matnes
