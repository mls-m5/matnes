#include "machine.h"

#include "apu2a03.h"
#include "nes_ppu.h"

#include <limits>
#include <stdexcept>
#include <utility>

namespace matnes {
namespace {
template <typename T> T &required(const std::unique_ptr<T> &device) {
    if (!device) throw std::invalid_argument("Machine requires cartridge, PPU clock and APU clock");
    return *device;
}
Region machineRegion(const Cartridge &cartridge, std::optional<Region> explicitRegion) {
    if (explicitRegion) return *explicitRegion;
    if (cartridge.profile()) return cartridge.profile()->region;
    return Region::Ntsc;
}
}

// The real devices for a ROM: the APU needs the region before construction.
Machine::DefaultParts Machine::defaultParts(cartrige::RomData rom, std::optional<Region> region) {
    DefaultParts parts;
    parts.cartridge = std::make_unique<Cartridge>(std::move(rom));
    parts.region = machineRegion(*parts.cartridge, region);
    parts.ppu = std::make_unique<NesPpu>();
    parts.apu = std::make_unique<Apu2A03>(parts.region);
    return parts;
}

Machine::Machine(cartrige::RomData rom, std::optional<Region> region) : Machine(defaultParts(std::move(rom), region)) {}
Machine::Machine(DefaultParts parts)
    : Machine(std::move(parts.cartridge), std::move(parts.ppu), std::move(parts.apu), nullptr, parts.region) {}

namespace {
std::unique_ptr<IControllerPorts> orDefault(std::unique_ptr<IControllerPorts> controllers) {
    return controllers ? std::move(controllers) : std::make_unique<StandardControllers>();
}
}

Machine::Machine(std::unique_ptr<Cartridge> cartridge, std::unique_ptr<IPpu> ppu,
                 std::unique_ptr<IApu> apu, std::unique_ptr<IControllerPorts> controllers,
                 std::optional<Region> region)
    : _cartridge(std::move(cartridge)), _ppu(std::move(ppu)), _apu(std::move(apu)),
      _controllers(orDefault(std::move(controllers))),
      _io(required(_cartridge), required(_ppu), required(_apu), *_controllers, _oamDma),
      _timing(timingFor(machineRegion(*_cartridge, region))) {
    // RAM stays inside Bus; every other CPU address is decoded by _io.
    if (!_cpu.connect(_io)) throw std::logic_error("could not connect CPU address map");
    _ppu->attachCartridge(*_cartridge);
    _ppu->setTiming(_timing);
    _cpu.beginColdStart();
    // Reset goes through the very same scheduler as every subsequent cycle.
    for (unsigned cycle = 0; cycle < 7; ++cycle) tickCpuCycle();
}

// OAM DMA ($4014): one halt cycle, one more if the first transfer cycle would
// be a "put" (odd) cycle, then 256 get/put pairs through the real CPU bus
// into $2004. 513 or 514 CPU cycles; the CPU only holds meanwhile.
// Advances the DMC DMA by one held CPU cycle. `canGet`: this cycle may carry
// the read (alone, or an OAM get cycle). Returns true when it read this cycle.
bool Machine::dmcDmaCycle(bool getCycle, bool canGet) {
    switch (_dmc.phase) {
    case DmcPhase::Halt: _dmc.phase = DmcPhase::Dummy; return false;
    case DmcPhase::Dummy: _dmc.phase = getCycle ? DmcPhase::Align : DmcPhase::Get; return false; // Next has other parity.
    case DmcPhase::Align: _dmc.phase = DmcPhase::Get; return false;
    case DmcPhase::Get:
        if (!getCycle || !canGet) return false; // Wait for a get cycle (only during OAM DMA).
        // Read through the CPU bus: current mapper banks, open bus updated.
        _apu->dmcDmaComplete(_cpu.ramBig(_dmc.address));
        _dmc.phase = DmcPhase::Idle;
        ++_dmc.transfers;
        return true;
    case DmcPhase::Idle: return false;
    }
    return false;
}

void Machine::oamDmaCycle() {
    const bool getCycle = (_clocks.cpuCycles & 1u) == 0;
    switch (_dma.phase) {
    case DmaPhase::Halt:
        _dma.phase = getCycle ? DmaPhase::Align : DmaPhase::Get; // Next cycle has the other parity.
        break;
    case DmaPhase::Align: _dma.phase = DmaPhase::Get; break;
    case DmaPhase::Get:
        _dma.latch = _cpu.ramBig(static_cast<uint16_t>((_dma.page << 8) | _dma.index));
        _dma.phase = DmaPhase::Put;
        break;
    case DmaPhase::Put:
        _cpu.store(0x2004, _dma.latch);
        _dma.phase = ++_dma.index == 256 ? DmaPhase::Idle : DmaPhase::Get;
        if (_dma.phase == DmaPhase::Idle) ++_dma.transfers;
        break;
    case DmaPhase::Idle: break;
    }
}

void Machine::tickCpuCycle() {
    const bool getCycle = (_clocks.cpuCycles & 1u) == 0; // Same parity rule as oamDmaCycle.
    if (_dma.phase != DmaPhase::Idle) {
        _cpu.holdCycle();
        // A ready DMC transfer takes an OAM get cycle; OAM then realigns.
        if (_dmc.phase != DmcPhase::Idle && dmcDmaCycle(getCycle, _dma.phase == DmaPhase::Get)) {
            _dma.phase = DmaPhase::Align;
        } else {
            oamDmaCycle();
        }
    } else if (_dmc.phase != DmcPhase::Idle) {
        _cpu.holdCycle();
        (void)dmcDmaCycle(getCycle, true);
    } else if (_stallRemaining != 0) {
        _cpu.holdCycle();
        --_stallRemaining;
    } else {
        _cpu.tick();
        if (_oamDma.requested) {
            // The $4014 write was this cycle; the transfer starts on the next.
            _oamDma.requested = false;
            _dma = {DmaPhase::Halt, *_oamDma.page, 0, 0, _dma.transfers};
        }
    }
    ++_clocks.cpuCycles;
    _cartridge->clockCpu();
    ++_clocks.mapperCycles;
    _apu->clockCpu();
    ++_clocks.apuCycles;
    if (_dmc.phase == DmcPhase::Idle) {
        if (const auto address = _apu->dmcDmaRequest()) _dmc = {DmcPhase::Halt, *address, _dmc.transfers};
    }
    if (_cycleListener) _cycleListener->onCpuCycle();
    // NTSC: exactly 3 dots. PAL: 3 or 4 dots, 16 per 5 CPU cycles.
    const unsigned dots = ppuDotsForCpuCycle(_timing, _ppuPhase);
    for (unsigned dot = 0; dot < dots; ++dot) {
        _ppu->clockDot(*_cartridge);
        ++_clocks.ppuDots;
        // Sample each dot, not just the final level: an asserted/deasserted
        // pulse inside this CPU cycle must still reach the CPU's edge latch.
        _cpu.setNmiLine(_ppu->nmiAsserted());
    }
    // These levels are available to the following CPU tick's interrupt poll.
    _cpu.setIrqLine(_cartridge->irqPending() || _apu->irqPending());
}

void Machine::stallCpuCycles(uint64_t cycles) {
    if (cycles > std::numeric_limits<uint64_t>::max() - _stallRemaining) {
        throw std::overflow_error("CPU stall cycle count overflow");
    }
    _stallRemaining += cycles;
}

bool Machine::runUntilFrame(uint64_t maxCycles) {
    const uint64_t frame = _ppu->frameNumber();
    for (uint64_t cycle = 0; cycle < maxCycles; ++cycle) {
        tickCpuCycle();
        if (_ppu->frameNumber() != frame) return true;
    }
    return false;
}
void Machine::saveState(StateWriter &out) const {
    out.beginSection("CPU ");
    _cpu.saveState(out);
    out.endSection();
    out.beginSection("MACH");
    out.u64(_clocks.cpuCycles);
    out.u64(_clocks.mapperCycles);
    out.u64(_clocks.apuCycles);
    out.u64(_clocks.ppuDots);
    out.u32(_ppuPhase);
    out.u64(_stallRemaining);
    out.boolean(_oamDma.page.has_value());
    out.u8(_oamDma.page.value_or(0));
    out.boolean(_oamDma.requested);
    out.u8(static_cast<uint8_t>(_dma.phase));
    out.u8(_dma.page);
    out.u16(_dma.index);
    out.u8(_dma.latch);
    out.u64(_dma.transfers);
    out.u8(static_cast<uint8_t>(_dmc.phase));
    out.u16(_dmc.address);
    out.u64(_dmc.transfers);
    out.endSection();
    out.beginSection("PPU ");
    _ppu->saveState(out);
    out.endSection();
    out.beginSection("APU ");
    _apu->saveState(out);
    out.endSection();
    out.beginSection("MAPR");
    _cartridge->saveState(out);
    out.endSection();
    out.beginSection("CTRL");
    _controllers->saveState(out);
    out.endSection();
}

void Machine::loadState(StateReader &in) {
    auto cpu = in.section("CPU ");
    _cpu.loadState(cpu);
    cpu.finish();
    auto machine = in.section("MACH");
    MachineClocks clocks;
    clocks.cpuCycles = machine.u64();
    clocks.mapperCycles = machine.u64();
    clocks.apuCycles = machine.u64();
    clocks.ppuDots = machine.u64();
    const uint32_t phase = StateReader::bounded<uint32_t>(machine.u32(), _timing.ppuDivider, "PPU clock phase");
    const uint64_t stall = machine.u64();
    const bool hasPage = machine.boolean();
    const uint8_t page = machine.u8();
    const bool requested = machine.boolean();
    OamDma dma;
    dma.phase = static_cast<DmaPhase>(StateReader::bounded<uint8_t>(machine.u8(), 4, "OAM DMA phase"));
    dma.page = machine.u8();
    dma.index = StateReader::bounded<uint16_t>(machine.u16(), 256, "OAM DMA index");
    dma.latch = machine.u8();
    dma.transfers = machine.u64();
    DmcDma dmc;
    dmc.phase = static_cast<DmcPhase>(StateReader::bounded<uint8_t>(machine.u8(), 4, "DMC DMA phase"));
    dmc.address = machine.u16();
    dmc.transfers = machine.u64();
    machine.finish();
    _clocks = clocks;
    _ppuPhase = phase;
    _stallRemaining = stall;
    _oamDma.page = hasPage ? std::optional<uint8_t>(page) : std::nullopt;
    _oamDma.requested = requested;
    _dma = dma;
    _dmc = dmc;
    auto ppu = in.section("PPU ");
    _ppu->loadState(ppu);
    ppu.finish();
    auto apu = in.section("APU ");
    _apu->loadState(apu);
    apu.finish();
    auto mapper = in.section("MAPR");
    _cartridge->loadState(mapper);
    mapper.finish();
    auto controllers = in.section("CTRL");
    _controllers->loadState(controllers);
    controllers.finish();
    in.finish();
}
} // namespace matnes
