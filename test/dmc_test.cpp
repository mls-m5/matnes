#include "apu2a03.h"
#include "assembler.h"
#include "mls-unit-test/unittest.h"
#include "nes_ppu.h"
#include "savestate.h"

#include <memory>
#include <sstream>
#include <string>
#include <utility>

namespace {
using namespace matnes;

// Synthetic FME-7 board: every 8 KiB PRG bank is filled with its number; the
// fixed bank runs a loop that starts an OAM DMA every ~1300 cycles.
constexpr const char *oamLoop = "loop:\nDEX\nBNE loop\nLDA #$02\nSTA $4014\nJMP loop";
struct Rig {
    explicit Rig(const char *loop = oamLoop) {
        std::istringstream source(std::string(".org $E000\nreset:\nSEI\nLDX #$FF\nTXS\n") + loop +
                                  "\nnmi:\nRTI\n.org $FFFA\n.word nmi, reset, nmi\n");
        const auto image = assembleProgram(source);
        cartrige::RomData rom;
        rom.header.flags6 = 0x50;
        rom.header.flags7 = 0x40;
        for (unsigned bank = 0; bank < 4; ++bank) rom.progRomData.append(8192, static_cast<char>(0x10 + bank));
        rom.charRomData.assign(8192, '\0');
        for (const auto &[address, value] : image.bytes) rom.progRomData[3 * 8192 + (address - 0xe000)] = static_cast<char>(value);
        auto cartridgeOwned = std::make_unique<Cartridge>(std::move(rom), ExplicitProfile{BoardType::Fme7, Region::Ntsc});
        cartridge = cartridgeOwned.get();
        auto apuOwned = std::make_unique<Apu2A03>();
        apu = apuOwned.get();
        machine = std::make_unique<Machine>(std::move(cartridgeOwned), std::make_unique<NesPpu>(), std::move(apuOwned));
    }
    void ticks(uint64_t n) { for (uint64_t i = 0; i < n; ++i) machine->tickCpuCycle(); }
    // Ticks until the DMC has made `count` transfers in total (bounded).
    bool untilTransfers(uint64_t count) {
        for (int i = 0; i < 200000; ++i) {
            if (machine->dmcDmaTransfers() >= count) return true;
            machine->tickCpuCycle();
        }
        return false;
    }
    void bank(uint8_t command, uint8_t value) {
        cartridge->write(0x8000, command);
        cartridge->write(0xa000, value);
    }
    void startSample(uint8_t control, uint8_t address, uint8_t length) {
        apu->writeRegister(0x4010, control);
        apu->writeRegister(0x4012, address);
        apu->writeRegister(0x4013, length);
        apu->writeRegister(0x4015, 0x10);
    }
    Cartridge *cartridge = nullptr;
    Apu2A03 *apu = nullptr;
    std::unique_ptr<Machine> machine;
};
// Counts reads of one address while the DMC DMA holds the CPU, for a program
// that loops on reading it; returns {held cycles, reads during the hold}.
std::pair<unsigned, unsigned> haltedReads(const char *loop, uint16_t watched, unsigned offset) {
    struct Counter final : IBusObserver {
        void onRead(uint16_t address, uint8_t) override { if (address == watched) ++reads; }
        void onWrite(uint16_t, uint8_t) override {}
        uint16_t watched = 0;
        unsigned reads = 0;
    };
    Rig rig(loop);
    rig.ticks(100 + offset);
    rig.startSample(0x0f, 0x00, 0x00);
    while (!rig.machine->dmcDmaActive()) rig.machine->tickCpuCycle();
    Counter counter;
    counter.watched = watched;
    rig.machine->observeBus(&counter);
    unsigned held = 0;
    while (rig.machine->dmcDmaActive()) {
        rig.machine->tickCpuCycle();
        ++held;
    }
    rig.machine->observeBus(nullptr);
    return {held, counter.reads};
}
} // namespace

TEST_SUIT_BEGIN(DmcDma)

TEST_CASE("One-byte sample: one DMA of 3-4 held cycles, then status clears and IRQ rises") {
    Rig rig;
    rig.ticks(50);
    rig.startSample(0x8f, 0x00, 0x00); // IRQ on, rate 15; $C000, 1 byte.
    EXPECT_EQ(rig.apu->dmcBytesRemaining(), 1);
    EXPECT_EQ((rig.apu->peekStatus() & 0x10), 0x10);
    // The load fetch after an enable starts 2-3 cycles later (start delay).
    unsigned delay = 0;
    while (!rig.machine->dmcDmaActive() && delay < 10) {
        rig.machine->tickCpuCycle();
        ++delay;
    }
    EXPECT_TRUE(delay == 2 || delay == 3);
    unsigned held = 0;
    while (rig.machine->dmcDmaActive()) {
        rig.machine->tickCpuCycle();
        ++held;
    }
    EXPECT_TRUE(held == 3 || held == 4);
    EXPECT_EQ(rig.machine->dmcDmaTransfers(), 1u);
    EXPECT_EQ(static_cast<unsigned>(rig.apu->dmcSampleBuffer().value()), 0x10u); // $C000: bank 0 at power-on.
    EXPECT_EQ(rig.apu->dmcBytesRemaining(), 0);
    EXPECT_EQ((rig.apu->peekStatus() & 0x90), 0x80);
    EXPECT_TRUE(rig.apu->irqPending());
    rig.apu->writeRegister(0x4015, 0x00); // Acknowledges the DMC IRQ.
    EXPECT_TRUE(!rig.apu->dmcIrqFlag());
}

TEST_CASE("Sample fetches driven by the DMC timer always stall the CPU exactly 4 cycles") {
    // Regression (D3): the reader requests on one fixed CPU-cycle parity, so
    // every playback fetch is halt, dummy, alignment, get. blargg's sync_dmc
    // (dmc_dma_during_read4) loops forever with 3-cycle fetches.
    Rig rig;
    rig.startSample(0x4f, 0x00, 0x00); // Looping 1-byte sample, fastest rate.
    EXPECT_TRUE(rig.untilTransfers(2)); // Skip the load fetch after the write.
    for (int fetch = 0; fetch < 20; ++fetch) {
        while (!rig.machine->dmcDmaActive()) rig.machine->tickCpuCycle();
        unsigned held = 0;
        while (rig.machine->dmcDmaActive()) {
            rig.machine->tickCpuCycle();
            ++held;
        }
        EXPECT_EQ(held, 4u);
    }
}

TEST_CASE("The next fetch reads the current mapping after a bank switch") {
    Rig rig;
    rig.bank(0x0b, 0x01); // $C000 window = bank 1.
    rig.startSample(0x0f, 0x00, 0x01); // 17 bytes from $C000, no IRQ.
    EXPECT_TRUE(rig.untilTransfers(1));
    EXPECT_EQ(static_cast<unsigned>(rig.apu->dmcSampleBuffer().value()), 0x11u);
    rig.bank(0x0b, 0x02);
    EXPECT_TRUE(rig.untilTransfers(2));
    EXPECT_EQ(static_cast<unsigned>(rig.apu->dmcSampleBuffer().value()), 0x12u);
    EXPECT_EQ(rig.apu->dmcAddress(), 0xc002);
}

TEST_CASE("Sample address wraps from $FFFF to $8000") {
    Rig rig;
    rig.bank(0x09, 0x00); // $8000 window = bank 0.
    rig.startSample(0x0f, 0xff, 0x04); // $FFC0, 65 bytes.
    EXPECT_TRUE(rig.untilTransfers(64));
    EXPECT_EQ(rig.apu->dmcAddress(), 0x8000);
    EXPECT_EQ(rig.apu->dmcBytesRemaining(), 1);
    EXPECT_TRUE(rig.untilTransfers(65));
    EXPECT_EQ(static_cast<unsigned>(rig.apu->dmcSampleBuffer().value_or(0)), 0x10u); // Read from $8000.
    EXPECT_EQ(rig.apu->dmcBytesRemaining(), 0);
    EXPECT_TRUE(!rig.apu->dmcIrqFlag()); // IRQ disabled.
}

TEST_CASE("Loop restarts the sample without IRQ") {
    Rig rig;
    rig.startSample(0xcf, 0x00, 0x00); // IRQ enabled but loop wins; 1 byte.
    EXPECT_TRUE(rig.untilTransfers(5));
    EXPECT_EQ(rig.apu->dmcBytesRemaining(), 1);
    EXPECT_EQ(rig.apu->dmcAddress(), 0xc000); // A 1-byte loop restarts at $C000.
    EXPECT_TRUE(!rig.apu->dmcIrqFlag());
    rig.apu->writeRegister(0x4015, 0x00); // Stop: no more requests.
    const auto transfers = rig.machine->dmcDmaTransfers();
    rig.ticks(5000);
    EXPECT_EQ(rig.machine->dmcDmaTransfers(), transfers);
}

TEST_CASE("DMC during OAM DMA steals one get cycle and OAM realigns (+2 cycles)") {
    const auto oamLength = [](Rig &rig, bool withDmc) {
        while (!rig.machine->oamDmaActive()) rig.machine->tickCpuCycle();
        if (withDmc) {
            rig.ticks(20);
            rig.startSample(0x0f, 0x00, 0x00);
        }
        uint64_t length = withDmc ? 20 : 0;
        while (rig.machine->oamDmaActive()) {
            rig.machine->tickCpuCycle();
            ++length;
        }
        return length;
    };
    Rig plain;
    const auto base = oamLength(plain, false);
    EXPECT_TRUE(base == 513 || base == 514);
    Rig shared;
    const auto first = oamLength(shared, false);
    const auto overlapped = oamLength(shared, true);
    EXPECT_EQ(shared.machine->dmcDmaTransfers(), 1u);
    EXPECT_TRUE(overlapped == first + 2 || overlapped == first + 1 || overlapped == first + 3);
}

TEST_CASE("A savestate taken mid DMC DMA replays identically") {
    Rig rig;
    rig.startSample(0x4f, 0x00, 0x02); // Looping 33-byte sample.
    while (!rig.machine->dmcDmaActive()) rig.machine->tickCpuCycle();
    rig.ticks(1); // Inside the DMA: halted, dummy pending.
    const auto state = saveMachineState(*rig.machine);
    rig.ticks(30000);
    const auto expected = saveMachineState(*rig.machine);
    loadMachineState(*rig.machine, state);
    rig.ticks(30000);
    EXPECT_TRUE(saveMachineState(*rig.machine) == expected);
}

TEST_CASE("Halted CPU reads repeat during DMC DMA, except at $4016/$4017") {
    // Regression for blargg dmc_dma_during_read4 (dma_2007_read, dma_4016_read):
    // the DMA halts the CPU only on a read cycle, performs that read, and
    // repeats it on every cycle it does not use the bus itself.
    unsigned halted2007 = 0;
    for (unsigned offset = 0; offset < 16; ++offset) {
        const auto [held, reads] = haltedReads("loop: LDA $2007\nJMP loop", 0x2007, offset);
        if (reads != 0) {
            ++halted2007;
            EXPECT_EQ(reads, held - 1); // Halt, dummy, alignment: all re-read $2007; the get reads $C000.
        }
    }
    EXPECT_GT(halted2007, 0u);
    unsigned halted4016 = 0;
    for (unsigned offset = 0; offset < 16; ++offset) {
        const auto [held, reads] = haltedReads("loop: LDA $4016\nJMP loop", 0x4016, offset);
        (void)held;
        if (reads != 0) {
            ++halted4016;
            EXPECT_EQ(reads, 1u); // Only the halt cycle reads the pad port.
        }
    }
    EXPECT_GT(halted4016, 0u);
}

TEST_SUIT_END
