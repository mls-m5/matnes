#pragma once

#include "cpu.h"
#include "cpu_io_map.h"
#include "machine_devices.h"
#include "timing_profile.h"
#include <memory>

namespace matnes {
struct MachineClocks {
    uint64_t cpuCycles = 0;
    uint64_t mapperCycles = 0;
    uint64_t apuCycles = 0;
    uint64_t ppuDots = 0;
};

// Called once per CPU cycle after the APU has been clocked (audio sampling).
// Must not touch emulated state.
class ICycleListener {
public:
    virtual ~ICycleListener() = default;
    virtual void onCpuCycle() = 0;
};

// One deterministic machine clock owner. Machine(rom) builds the real PPU and
// APU; the injection constructor takes any devices, e.g. counting test doubles.
class Machine {
public:
    // Real devices: NesPpu and Apu2A03 for the selected region.
    // Region: an explicit argument wins; otherwise the cartridge's board
    // profile (B5: known dump or explicit profile); without a profile, NTSC.
    // Machine never derives the region from the ROM by itself.
    explicit Machine(cartrige::RomData rom, std::optional<Region> region = std::nullopt);
    Machine(std::unique_ptr<Cartridge> cartridge, std::unique_ptr<IPpu> ppu,
            std::unique_ptr<IApu> apu, std::unique_ptr<IControllerPorts> controllers = nullptr,
            std::optional<Region> region = std::nullopt);
    Machine(const Machine &) = delete;
    Machine &operator=(const Machine &) = delete;
    Machine(Machine &&) = delete;
    Machine &operator=(Machine &&) = delete;

    void tickCpuCycle();
    void tick() { tickCpuCycle(); } // Compatibility with CPU diagnostic callers.
    bool runUntilFrame(uint64_t maxCycles);
    void stallCpuCycles(uint64_t cycles);
    uint64_t stalledCyclesRemaining() const { return _stallRemaining; }
    void requestReset() { _cpu.requestReset(); }
    // Rebase diagnostic CPU trace state only, never the device clock history.
    void initializeTestState(const cpu::Cpu::InstructionTrace &state) { _cpu.initializeTestState(state); }
    void observeBus(IBusObserver *observer) { _cpu.observeBus(observer); }
    void setCycleListener(ICycleListener *listener) { _cycleListener = listener; }
    std::optional<uint8_t> peek(uint16_t address) const { return _cpu.peek(address); }
    // Debugger write to internal RAM ($0000..1FFF), outside emulated time.
    bool pokeRam(uint16_t address, uint8_t value) { return _cpu.pokeRam(address, value); }
    std::optional<cpu::Cpu::InstructionTrace> instructionTrace() const {
        if (_stallRemaining != 0 || _dma.phase != DmaPhase::Idle) return std::nullopt;
        return _cpu.instructionTrace();
    }
    const cpu::Cpu &cpu() const { return _cpu; }
    const Cartridge &cartridge() const { return *_cartridge; }
    const MachineClocks &clocks() const { return _clocks; }
    const TimingProfile &timing() const { return _timing; }
    // Master-clock remainder carried between CPU cycles, in master/ppuDivider units.
    uint32_t ppuPhase() const { return _ppuPhase; }
    const IPpu &ppuClock() const { return *_ppu; }
    const IApu &apuClock() const { return *_apu; }
    const IControllerPorts &controllers() const { return *_controllers; }
    // The only input path for frontends and replays: held buttons per port.
    void setButtons(unsigned port, uint8_t mask) { _controllers->setButtons(port, mask); }
    // Last page written to $4014 (stays after the transfer, for diagnostics).
    std::optional<uint8_t> pendingOamDmaPage() const { return _oamDma.page; }
    // True while OAM DMA holds the CPU (halt, alignment, 256 get/put pairs).
    bool oamDmaActive() const { return _dma.phase != DmaPhase::Idle; }
    uint64_t oamDmaTransfers() const { return _dma.transfers; }
    bool dmcDmaActive() const { return _dmc.phase != DmcPhase::Idle; }
    uint64_t dmcDmaTransfers() const { return _dmc.transfers; }
    uint8_t openBus() const { return _cpu.openBus(); }
    // ST1: every component as a tagged section (CPU+RAM, machine clocks and
    // DMA, PPU, APU, mapper, controllers). Use saveMachineState/
    // loadMachineState (savestate.h) for the versioned, checked file format.
    void saveState(StateWriter &out) const;
    void loadState(StateReader &in);
private:
    struct DefaultParts {
        std::unique_ptr<Cartridge> cartridge;
        std::unique_ptr<IPpu> ppu;
        std::unique_ptr<IApu> apu;
        Region region = Region::Ntsc;
    };
    static DefaultParts defaultParts(cartrige::RomData rom, std::optional<Region> region);
    explicit Machine(DefaultParts parts);
    struct OamDmaRequest final : IOamDmaPort {
        void requestOamDma(uint8_t value) override { page = value; requested = true; }
        std::optional<uint8_t> page;
        bool requested = false;
    };
    enum class DmaPhase : uint8_t { Idle, Halt, Align, Get, Put };
    struct OamDma {
        DmaPhase phase = DmaPhase::Idle;
        uint8_t page = 0;
        uint16_t index = 0;
        uint8_t latch = 0;
        uint64_t transfers = 0;
    };
    void oamDmaCycle();
    // E2 DMC sample DMA: halt, dummy, optional alignment, get (3-4 cycles);
    // during OAM DMA it steals one get cycle and OAM realigns (+2 cycles).
    enum class DmcPhase : uint8_t { Idle, Halt, Dummy, Align, Get };
    struct DmcDma {
        DmcPhase phase = DmcPhase::Idle;
        uint16_t address = 0;
        uint64_t transfers = 0;
    };
    bool dmcDmaCycle(bool getCycle, bool shared);
    std::unique_ptr<Cartridge> _cartridge;
    std::unique_ptr<IPpu> _ppu;
    std::unique_ptr<IApu> _apu;
    std::unique_ptr<IControllerPorts> _controllers;
    OamDmaRequest _oamDma;
    OamDma _dma;
    DmcDma _dmc;
    CpuIoMap _io;
    cpu::Cpu _cpu;
    MachineClocks _clocks;
    const TimingProfile &_timing;
    uint32_t _ppuPhase = 0;
    uint64_t _stallRemaining = 0;
    ICycleListener *_cycleListener = nullptr;
};
} // namespace matnes
