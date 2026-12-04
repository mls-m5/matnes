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
    _dmcRequestFlag = _apu->dmcDmaRequestFlag();
    _nesPpu = dynamic_cast<NesPpu *>(_ppu.get());
    _nesApu = dynamic_cast<Apu2A03 *>(_apu.get());
    _cpu.beginColdStart();
    // Reset goes through the very same scheduler as every subsequent cycle.
    for (unsigned cycle = 0; cycle < 7; ++cycle) tickCpuCycle();
}

// One held CPU cycle inside the DMA loop (nesdev "DMA"; mirrors Mesen's
// ProcessPendingDma). Gets happen on even cycles, puts on odd ones.
void Machine::dmaCycle(bool getCycle) {
    _cpu.holdCycle();
    // Decide with the flags as they stood at the start of this cycle; every
    // cycle (OAM ones too) then counts as the DMC's halt or dummy cycle.
    const bool dmcReady = _dma.dmc && !_dma.needHalt && !_dma.needDummy;
    if (_dma.needHalt) _dma.needHalt = false;
    else if (_dma.needDummy) _dma.needDummy = false;
    const auto repeatHaltedRead = [this] {
        if (!_dma.skipDummyReads) (void)_cpu.ramBig(_dma.haltAddress);
    };
    if (getCycle) {
        if (dmcReady) {
            // Through the CPU bus: current mapper banks, open bus updated.
            _apu->dmcDmaComplete(_cpu.ramBig(_dma.dmcAddress));
            _dma.dmc = false;
            ++_dma.dmcTransfers;
        } else if (_dma.sprite) {
            _dma.value = _cpu.ramBig(static_cast<uint16_t>((_dma.page << 8) | _dma.spriteAddress));
            ++_dma.spriteAddress;
            ++_dma.spriteCount;
        } else {
            repeatHaltedRead();
        }
    } else if (_dma.sprite && (_dma.spriteCount & 1u) != 0) {
        _cpu.store(0x2004, _dma.value);
        if (++_dma.spriteCount == 512) {
            _dma.sprite = false;
            ++_dma.oamTransfers;
        }
    } else {
        repeatHaltedRead(); // Alignment, or the DMC's dummy cycle.
    }
    if (!_dma.sprite && !_dma.dmc) _dma.halted = false;
}

void Machine::tickCpuCycle() {
    const bool getCycle = (_clocks.cpuCycles & 1u) == 0;
    std::optional<BusAccess> next;
    if (_dma.halted) {
        dmaCycle(getCycle);
    } else if (_stallRemaining != 0) {
        _cpu.holdCycle();
        --_stallRemaining;
    } else if ((_dma.sprite || _dma.dmc) && _dma.needHalt && (next = _cpu.nextBusAccess()) && !next->write) {
        // Halt cycle: the CPU's read happens (value unused); the CPU repeats
        // it for real once the DMA lets go.
        _cpu.holdCycle();
        (void)_cpu.ramBig(next->address);
        _dma.needHalt = false;
        _dma.halted = true;
        _dma.haltAddress = next->address;
        _dma.skipDummyReads = next->address == 0x4016 || next->address == 0x4017;
    } else {
        _cpu.tick(); // Writes are never halted; a pending DMA waits.
        if (_oamDma.requested) {
            // The $4014 write was this cycle; the DMA halts on the next read.
            _oamDma.requested = false;
            _dma.sprite = true;
            _dma.needHalt = true;
            _dma.page = *_oamDma.page;
            _dma.spriteCount = 0;
            _dma.spriteAddress = 0;
        }
    }
    ++_clocks.cpuCycles;
    _cartridge->clockCpu();
    ++_clocks.mapperCycles;
    if (_nesApu) _nesApu->clockCpu();
    else _apu->clockCpu();
    ++_clocks.apuCycles;
    if (!_dma.dmc && (_dmcRequestFlag == nullptr || *_dmcRequestFlag)) {
        if (const auto address = _apu->dmcDmaRequest()) {
            _dma.dmc = true;
            _dma.dmcAddress = *address;
            _dma.needHalt = true;
            _dma.needDummy = true;
        }
    }
    if (_cycleListener) _cycleListener->onCpuCycle();
    // NTSC: exactly 3 dots. PAL: 3 or 4 dots, 16 per 5 CPU cycles.
    const unsigned dots = ppuDotsForCpuCycle(_timing, _ppuPhase);
    const unsigned levels = _nesPpu ? _nesPpu->clockDots(*_cartridge, dots) : _ppu->clockDots(*_cartridge, dots);
    _clocks.ppuDots += dots;
    // Sample each dot, not just the final level: an asserted/deasserted
    // pulse inside this CPU cycle must still reach the CPU's edge latch. A
    // constant level (nearly every cycle) is one call with the same effect.
    if (levels == 0) {
        _cpu.setNmiLine(false);
    } else if (levels == (1u << dots) - 1u) {
        _cpu.setNmiLine(true);
    } else {
        for (unsigned dot = 0; dot < dots; ++dot) _cpu.setNmiLine(((levels >> dot) & 1u) != 0);
    }
    // These levels are available to the following CPU tick's interrupt
    // poll; the APU's own level one cycle later (see _apuIrqSeen).
    _cpu.setIrqLine(_cartridge->irqPending() || _apuIrqSeen);
    _apuIrqSeen = _nesApu ? _nesApu->irqPending() : _apu->irqPending();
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
        if ((_nesPpu ? _nesPpu->frameNumber() : _ppu->frameNumber()) != frame) return true;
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
    for (const bool flag : {_dma.halted, _dma.needHalt, _dma.needDummy, _dma.sprite, _dma.dmc, _dma.skipDummyReads}) {
        out.boolean(flag);
    }
    out.u16(_dma.haltAddress);
    out.u16(_dma.dmcAddress);
    out.u8(_dma.page);
    out.u16(_dma.spriteCount);
    out.u8(_dma.spriteAddress);
    out.u8(_dma.value);
    out.u64(_dma.oamTransfers);
    out.u64(_dma.dmcTransfers);
    out.boolean(_apuIrqSeen); // Appended; older version-5 states lack it.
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
    Dma dma;
    for (bool *flag : {&dma.halted, &dma.needHalt, &dma.needDummy, &dma.sprite, &dma.dmc, &dma.skipDummyReads}) {
        *flag = machine.boolean();
    }
    dma.haltAddress = machine.u16();
    dma.dmcAddress = machine.u16();
    dma.page = machine.u8();
    dma.spriteCount = StateReader::bounded<uint16_t>(machine.u16(), 512, "OAM DMA step");
    dma.spriteAddress = machine.u8();
    dma.value = machine.u8();
    dma.oamTransfers = machine.u64();
    dma.dmcTransfers = machine.u64();
    const std::optional<bool> apuIrqSeen = machine.remaining() > 0 ? std::optional<bool>(machine.boolean()) : std::nullopt;
    machine.finish();
    _clocks = clocks;
    _ppuPhase = phase;
    _stallRemaining = stall;
    _oamDma.page = hasPage ? std::optional<uint8_t>(page) : std::nullopt;
    _oamDma.requested = requested;
    _dma = dma;
    auto ppu = in.section("PPU ");
    _ppu->loadState(ppu);
    ppu.finish();
    auto apu = in.section("APU ");
    _apu->loadState(apu);
    apu.finish();
    // States written before the field existed: the APU's level now is the
    // level one cycle ago unless it changed in the very last cycle.
    _apuIrqSeen = apuIrqSeen.value_or(_apu->irqPending());
    auto mapper = in.section("MAPR");
    _cartridge->loadState(mapper);
    mapper.finish();
    auto controllers = in.section("CTRL");
    _controllers->loadState(controllers);
    controllers.finish();
    in.finish();
}
} // namespace matnes
