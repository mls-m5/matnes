#include "assembler.h"
#include "machine.h"
#include "mapper69.h"
#include "mls-unit-test/unittest.h"

#include <array>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {
using namespace matnes;

// Synthetic board: every 8 KiB PRG bank and every 1 KiB CHR bank is filled
// with its own bank number. No game data.
cartrige::RomData fme7Rom(std::size_t prgBanks, std::size_t chrBanks) {
    cartrige::RomData rom;
    rom.header.flags6 = 0x50;
    rom.header.flags7 = 0x40; // Mapper 69
    rom.header.romSize = static_cast<uint8_t>(prgBanks / 2);
    rom.header.chRomSize = static_cast<uint8_t>(chrBanks / 8);
    for (std::size_t bank = 0; bank < prgBanks; ++bank) {
        rom.progRomData.append(Fme7Mapper::prgBankSize, static_cast<char>(bank));
    }
    for (std::size_t bank = 0; bank < chrBanks; ++bank) {
        rom.charRomData.append(Fme7Mapper::chrBankSize, static_cast<char>(bank));
    }
    return rom;
}

// Synthetic dumps are unknown boards, so they need a manual profile.
const ExplicitProfile fme7Ntsc{BoardType::Fme7, Region::Ntsc, 8 * 1024, false};

void command(IMapper &mapper, uint8_t cmd, uint8_t parameter, uint16_t cmdAddress = 0x8000,
             uint16_t parameterAddress = 0xa000) {
    EXPECT_TRUE(mapper.write(cmdAddress, cmd));
    EXPECT_TRUE(mapper.write(parameterAddress, parameter));
}

uint8_t cpuByte(const IMapper &mapper, uint16_t address) { return mapper.peek(address).value(); }

// The four 8 KiB CPU windows at $8000/$A000/$C000/$E000 by their first byte.
void readPrgWindows(const IMapper &mapper, std::array<uint8_t, 4> &banks) {
    for (unsigned w = 0; w < 4; ++w) {
        const auto start = static_cast<uint16_t>(0x8000 + w * 0x2000);
        const auto end = static_cast<uint16_t>(start + 0x1fff);
        banks[w] = cpuByte(mapper, start);
        EXPECT_EQ(cpuByte(mapper, end), banks[w]);
    }
}
std::array<uint8_t, 4> prgWindows(const IMapper &mapper) {
    std::array<uint8_t, 4> banks{};
    readPrgWindows(mapper, banks);
    return banks;
}

void readChrSlots(const IMapper &mapper, std::array<uint8_t, 8> &banks) {
    for (unsigned slot = 0; slot < 8; ++slot) {
        const auto start = static_cast<uint16_t>(slot * 0x400);
        banks[slot] = mapper.ppuPeek(start).value();
        EXPECT_EQ(mapper.ppuPeek(static_cast<uint16_t>(start + 0x3ff)).value(), banks[slot]);
    }
}
std::array<uint8_t, 8> chrSlots(const IMapper &mapper) {
    std::array<uint8_t, 8> banks{};
    readChrSlots(mapper, banks);
    return banks;
}

class ApuIrqDouble final : public IApu {
public:
    void clockCpu() override {}
    bool irqPending() const override { return irq; }
    void writeRegister(uint16_t, uint8_t) override {}
    uint8_t readStatus() override { return 0; }
    uint8_t peekStatus() const override { return 0; }
    bool irq = false;
};

// Records the machine cycle number (1-based, as clocks().cpuCycles reads after
// that tick) of the interesting bus transactions in the integration program.
class Recorder final : public IBusObserver {
public:
    explicit Recorder(const Machine *&machine) : _machine(machine) {}
    void onRead(uint16_t address, uint8_t) override {
        if (address == 0xfffe && vectorRead == 0) vectorRead = now();
    }
    void onWrite(uint16_t address, uint8_t value) override {
        if (address == 0xa000 && value == 0x81) armWrite = now();
    }
    uint64_t vectorRead = 0;
    uint64_t armWrite = 0;
private:
    uint64_t now() const { return _machine->clocks().cpuCycles + 1; }
    const Machine *&_machine;
};

// Original synthetic test program: arm a $0040-cycle mapper IRQ, CLI, spin.
// The handler counts in $10, acknowledges via command D (stopping the
// counter) and returns.
const char *irqProgram = R"(
.org $E000
reset:
    LDA #$0E
    STA $8000
    LDA #$40
    STA $A000
    LDA #$0F
    STA $8000
    LDA #$00
    STA $A000
    LDA #$0D
    STA $8000
    LDA #$81
    STA $A000
    CLI
loop:
    JMP loop
irq:
    INC $10
    LDA #$00
    STA $A000
    RTI
.org $FFFA
.word irq, reset, irq
)";

cartrige::RomData irqProgramRom() {
    auto rom = fme7Rom(4, 8);
    std::istringstream source(irqProgram);
    const auto image = assembleProgram(source);
    for (const auto &[address, value] : image.bytes) {
        if (address < 0xe000) throw std::logic_error("IRQ program must live in the fixed bank");
        rom.progRomData[3 * Fme7Mapper::prgBankSize + (address - 0xe000)] = static_cast<char>(value);
    }
    return rom;
}

struct IrqRig {
    explicit IrqRig() : recorder(observed) {
        auto apuOwned = std::make_unique<ApuIrqDouble>();
        apu = apuOwned.get();
        machine = std::make_unique<Machine>(std::make_unique<Cartridge>(irqProgramRom(), fme7Ntsc),
                                            std::make_unique<PpuClockCounter>(), std::move(apuOwned));
        observed = machine.get();
        machine->observeBus(&recorder);
    }
    void ticks(unsigned n) { for (unsigned i = 0; i < n; ++i) machine->tickCpuCycle(); }
    uint8_t counter() const { return machine->peek(0x10).value(); }
    const Machine *observed = nullptr;
    Recorder recorder;
    ApuIrqDouble *apu = nullptr;
    std::unique_ptr<Machine> machine;
};
} // namespace

TEST_SUIT_BEGIN(Mapper69)

TEST_CASE("Explicit FME-7 profile and the reset vector is in the fixed last bank before any write") {
    Cartridge cartridge(fme7Rom(16, 256), fme7Ntsc);
    EXPECT_EQ(cartridge.peek(0xfffc).value(), 15);
    EXPECT_EQ(cartridge.peek(0xfffd).value(), 15);
    Machine machine(std::make_unique<Cartridge>(fme7Rom(16, 256), fme7Ntsc), std::make_unique<PpuClockCounter>(),
                    std::make_unique<ApuClockCounter>());
    EXPECT_EQ(machine.cpu().PC(), 0x0f0f); // Reset vector read through the scheduler.
    EXPECT_TRUE(!machine.cartridge().irqPending());
    Fme7Mapper mapper(cartridge.rom());
    EXPECT_EQ(mapper.prgBankCount(), 16u);
    EXPECT_EQ(mapper.chrBankCount(), 256u);
    EXPECT_TRUE(prgWindows(mapper) == (std::array<uint8_t, 4>{0, 0, 0, 15}));
    EXPECT_EQ(cpuByte(mapper, 0x6000), 0); // Command 8 power-on: ROM bank 0.
}

TEST_CASE("Commands 9 A B switch only their own PRG window and E000 stays on the last bank") {
    const auto rom = fme7Rom(16, 8);
    Fme7Mapper mapper(rom);
    std::array<uint8_t, 4> expected{0, 0, 0, 15};
    for (uint8_t window = 0; window < 3; ++window) {
        for (uint8_t bank = 0; bank < 16; ++bank) {
            // Alternate the lowest and highest mirrored register addresses.
            const bool high = (bank & 1u) != 0;
            command(mapper, static_cast<uint8_t>(0x9 + window), bank, high ? 0x9fff : 0x8000, high ? 0xbfff : 0xa000);
            expected[window] = bank;
            EXPECT_TRUE(prgWindows(mapper) == expected);
        }
    }
    // Writes to C000..FFFF (5B ports, not FME-7) never move the fixed bank.
    for (uint16_t address : {uint16_t{0xc000}, uint16_t{0xe000}, uint16_t{0xffff}}) {
        EXPECT_TRUE(mapper.write(address, 0x00));
    }
    EXPECT_TRUE(prgWindows(mapper) == expected);
    EXPECT_EQ(cpuByte(mapper, 0xfffc), 15);
}

TEST_CASE("Commands 0 to 7 switch only their own 1 KiB CHR slot") {
    const auto rom = fme7Rom(4, 256);
    Fme7Mapper mapper(rom);
    std::array<uint8_t, 8> expected{};
    for (uint8_t slot = 0; slot < 8; ++slot) {
        for (unsigned bank = 0; bank < 256; bank += 17) {
            command(mapper, slot, static_cast<uint8_t>(bank));
            expected[slot] = static_cast<uint8_t>(bank);
            EXPECT_TRUE(chrSlots(mapper) == expected);
        }
        command(mapper, slot, static_cast<uint8_t>(255 - slot));
        expected[slot] = static_cast<uint8_t>(255 - slot);
        EXPECT_TRUE(chrSlots(mapper) == expected);
    }
    EXPECT_TRUE(!mapper.ppuPeek(0x2000));
    EXPECT_TRUE(mapper.ppuWrite(0x0000, 0x99)); // CHR-ROM write ignored.
    EXPECT_EQ(mapper.ppuPeek(0x0000).value(), expected[0]);
}

TEST_CASE("Command register uses the low nibble and bank numbers are reduced inside the ROM") {
    const auto rom = fme7Rom(8, 32);
    Fme7Mapper mapper(rom);
    command(mapper, 0xf9, 0x3f); // Command 9; bank 63 -> 7 of 8.
    EXPECT_EQ(cpuByte(mapper, 0x8000), 7);
    command(mapper, 0x0a, 0xc9); // Bits 7..6 are not bank bits: 9 -> 1 of 8.
    EXPECT_EQ(cpuByte(mapper, 0xa000), 1);
    command(mapper, 0x08, 0x3d); // $6000 ROM bank 61 -> 5 of 8.
    EXPECT_EQ(cpuByte(mapper, 0x6000), 5);
    command(mapper, 0x07, 0xff); // CHR bank 255 -> 31 of 32.
    EXPECT_EQ(mapper.ppuPeek(0x1fff).value(), 31);

    const auto odd = fme7Rom(3, 3); // Non power-of-two sizes stay in range.
    Fme7Mapper oddMapper(odd);
    command(oddMapper, 0x0b, 0x3f);
    EXPECT_EQ(cpuByte(oddMapper, 0xdfff), 0);
    command(oddMapper, 0x00, 0xfe);
    EXPECT_EQ(oddMapper.ppuPeek(0x03ff).value(), 254 % 3);
    EXPECT_EQ(cpuByte(oddMapper, 0xffff), 2);
}

TEST_CASE("Command 8 selects ROM or RAM at 6000 with enable and write protection") {
    const auto rom = fme7Rom(8, 8);
    Fme7Mapper mapper(rom);
    command(mapper, 0x8, 0x03); // ROM bank 3.
    EXPECT_EQ(cpuByte(mapper, 0x6000), 3);
    EXPECT_EQ(cpuByte(mapper, 0x7fff), 3);
    EXPECT_TRUE(mapper.write(0x6000, 0x5a)); // Owned by the cartridge, but ROM.
    EXPECT_EQ(cpuByte(mapper, 0x6000), 3);
    command(mapper, 0x8, 0x83); // RAM enable bit is irrelevant while ROM is selected.
    EXPECT_EQ(cpuByte(mapper, 0x7fff), 3);
    mapper.write(0x7fff, 0x5a);
    EXPECT_EQ(cpuByte(mapper, 0x7fff), 3);
    command(mapper, 0x8, 0xc0); // RAM selected and enabled.
    EXPECT_TRUE(mapper.write(0x6000, 0x5a));
    EXPECT_TRUE(mapper.write(0x7fff, 0xa5));
    EXPECT_EQ(cpuByte(mapper, 0x6000), 0x5a);
    EXPECT_EQ(cpuByte(mapper, 0x7fff), 0xa5);
    command(mapper, 0x8, 0x40); // RAM selected but disabled: open bus, protected.
    EXPECT_TRUE(!mapper.peek(0x6000));
    EXPECT_TRUE(!mapper.read(0x7fff));
    EXPECT_TRUE(mapper.write(0x6000, 0x99));
    command(mapper, 0x8, 0xc0);
    EXPECT_EQ(cpuByte(mapper, 0x6000), 0x5a); // Contents survive and the protected write was dropped.
    EXPECT_EQ(cpuByte(mapper, 0x7fff), 0xa5);
    command(mapper, 0x8, 0x03);
    EXPECT_EQ(cpuByte(mapper, 0x6000), 3);
    EXPECT_TRUE(!mapper.peek(0x5fff));
    EXPECT_TRUE(!mapper.write(0x5fff, 0));
}

TEST_CASE("Profile RAM size: no RAM is open bus and larger RAM is banked by command 8") {
    const auto rom = fme7Rom(4, 8);
    Fme7Mapper none(rom, 0);
    command(none, 0x8, 0xc0);
    EXPECT_TRUE(none.write(0x6000, 0x5a));
    EXPECT_TRUE(!none.peek(0x6000));
    EXPECT_TRUE(!none.peek(0x7fff));
    command(none, 0x8, 0x02);
    EXPECT_EQ(cpuByte(none, 0x6000), 2); // ROM at $6000 still works without RAM.

    Fme7Mapper two(rom, 16 * 1024);
    command(two, 0x8, 0xc0);
    two.write(0x6000, 0x10);
    command(two, 0x8, 0xc1);
    two.write(0x6000, 0x11);
    EXPECT_EQ(cpuByte(two, 0x6000), 0x11);
    command(two, 0x8, 0xc2); // Bank 2 of 2 wraps to bank 0.
    EXPECT_EQ(cpuByte(two, 0x6000), 0x10);
    EXPECT_THROW(Fme7Mapper(rom, 4096), std::runtime_error);
}

TEST_CASE("Command C maps logical nametables to physical CIRAM pages") {
    const auto rom = fme7Rom(4, 8);
    Fme7Mapper mapper(rom);
    const std::array<std::array<uint8_t, 4>, 4> expected = {{{0, 1, 0, 1}, {0, 0, 1, 1}, {0, 0, 0, 0}, {1, 1, 1, 1}}};
    for (uint8_t mode = 0; mode < 4; ++mode) {
        command(mapper, 0xc, static_cast<uint8_t>(mode | 0xfcu)); // Only bits 1..0 matter.
        for (unsigned table = 0; table < 4; ++table) {
            const auto start = static_cast<uint16_t>(0x2000 + table * 0x400);
            EXPECT_EQ(mapper.ciramPage(start), expected[mode][table]);
            EXPECT_EQ(mapper.ciramPage(static_cast<uint16_t>(start + 0x3ff)), expected[mode][table]);
            EXPECT_EQ(mapper.ciramPage(static_cast<uint16_t>(start + 0x1000)), expected[mode][table]);
        }
    }
}

TEST_CASE("CHR-RAM boards bank 8 KiB of writable pattern memory") {
    auto rom = fme7Rom(4, 0);
    Fme7Mapper mapper(rom);
    command(mapper, 0x0, 3);
    EXPECT_TRUE(mapper.ppuWrite(0x0010, 0x77));
    command(mapper, 0x5, 3);
    EXPECT_EQ(mapper.ppuPeek(0x1410).value(), 0x77);
}

TEST_CASE("Malformed FME-7 images are refused") {
    auto shortPrg = fme7Rom(4, 8);
    shortPrg.progRomData.resize(5000);
    EXPECT_THROW(Fme7Mapper{shortPrg}, std::runtime_error);
    auto noPrg = fme7Rom(0, 8);
    EXPECT_THROW(Fme7Mapper{noPrg}, std::runtime_error);
    auto oddChr = fme7Rom(4, 8);
    oddChr.charRomData.resize(1500);
    EXPECT_THROW(Fme7Mapper{oddChr}, std::runtime_error);
    auto fourScreen = fme7Rom(4, 8);
    fourScreen.header.flags6 |= 0x08;
    EXPECT_THROW(Fme7Mapper{fourScreen}, std::runtime_error);
}

TEST_CASE("E F load the counter and D=81 raises IRQ on the 0000 to FFFF underflow") {
    const auto rom = fme7Rom(4, 8);
    Fme7Mapper mapper(rom);
    command(mapper, 0xe, 0x02);
    command(mapper, 0xf, 0x00);
    EXPECT_EQ(mapper.irqCounter(), 0x0002);
    command(mapper, 0xd, 0x81);
    mapper.clockCpu();
    mapper.clockCpu();
    EXPECT_EQ(mapper.irqCounter(), 0x0000); // 0001 -> 0000 is not the IRQ edge.
    EXPECT_TRUE(!mapper.irqPending());
    mapper.clockCpu();
    EXPECT_EQ(mapper.irqCounter(), 0xffff);
    EXPECT_TRUE(mapper.irqPending());
    mapper.clockCpu();
    EXPECT_TRUE(mapper.irqPending()); // Level held until acknowledged.

    command(mapper, 0xd, 0x80); // Acknowledge, keep counting, IRQ disabled.
    EXPECT_TRUE(!mapper.irqPending());
    const auto before = mapper.irqCounter();
    mapper.clockCpu();
    EXPECT_EQ(mapper.irqCounter(), static_cast<uint16_t>(before - 1));
    command(mapper, 0xe, 0x00);
    command(mapper, 0xf, 0x00);
    mapper.clockCpu(); // Underflow with IRQ disabled: counts, no IRQ.
    EXPECT_EQ(mapper.irqCounter(), 0xffff);
    EXPECT_TRUE(!mapper.irqPending());

    command(mapper, 0xd, 0x01); // IRQ enabled but counter stopped.
    command(mapper, 0xe, 0x00);
    command(mapper, 0xf, 0x00);
    for (int i = 0; i < 10; ++i) mapper.clockCpu();
    EXPECT_EQ(mapper.irqCounter(), 0x0000);
    EXPECT_TRUE(!mapper.irqPending());
}

TEST_CASE("Any write to D acknowledges and E F write the counter bytes directly") {
    const auto rom = fme7Rom(4, 8);
    Fme7Mapper mapper(rom);
    command(mapper, 0xf, 0x12);
    command(mapper, 0xe, 0x34);
    EXPECT_EQ(mapper.irqCounter(), 0x1234);
    command(mapper, 0xe, 0x00);
    command(mapper, 0xf, 0x00);
    command(mapper, 0xd, 0x81);
    mapper.clockCpu();
    EXPECT_TRUE(mapper.irqPending());
    command(mapper, 0xd, 0x81); // Same value still acknowledges.
    EXPECT_TRUE(!mapper.irqPending());
    EXPECT_TRUE(mapper.counterEnabled() && mapper.irqEnabled());
    // Loading E/F mid-count changes the live counter; IRQ is not reloaded.
    command(mapper, 0xf, 0x00);
    command(mapper, 0xe, 0x00);
    mapper.clockCpu();
    EXPECT_TRUE(mapper.irqPending());
    command(mapper, 0x9, 0x01); // Other commands do not acknowledge.
    EXPECT_TRUE(mapper.irqPending());
    command(mapper, 0xd, 0x00);
    EXPECT_TRUE(!mapper.irqPending());
}

TEST_CASE("Integration: fixed-bank program takes the mapper IRQ once, counts in RAM and returns") {
    IrqRig rig;
    EXPECT_EQ(rig.machine->cpu().PC(), 0xe000);
    uint64_t lineHigh = 0;
    for (unsigned i = 0; i < 400 && lineHigh == 0; ++i) {
        rig.ticks(1);
        if (rig.machine->cartridge().irqPending()) lineHigh = rig.machine->clocks().cpuCycles;
    }
    EXPECT_NE(rig.recorder.armWrite, 0u);
    // The D write's own cycle clocks the counter once (bus access precedes the
    // mapper clock), so $0040 reaches the 0000->FFFF edge $40 cycles later.
    EXPECT_EQ(lineHigh, rig.recorder.armWrite + 0x40);
    EXPECT_EQ(rig.recorder.vectorRead, 0u); // CPU has not accepted it yet.
    rig.ticks(20);
    EXPECT_NE(rig.recorder.vectorRead, 0u);
    // Acceptance is a separate, later event. Reset (7) + six LDA/STA pairs
    // puts the D write on cycle 43 and the line on 107, inside the JMP loop
    // occupying cycles 106..108. That JMP's final-cycle poll sees the level
    // published after 107, so the 7-cycle IRQ sequence runs 109..115 and its
    // $FFFE vector fetch is sequence cycle 6, i.e. machine cycle 114.
    EXPECT_EQ(rig.recorder.armWrite, 43u);
    EXPECT_EQ(lineHigh, 107u);
    EXPECT_EQ(rig.recorder.vectorRead, lineHigh + 7);
    rig.ticks(200);
    EXPECT_EQ(rig.counter(), 1);
    EXPECT_TRUE(!rig.machine->cartridge().irqPending());
    const auto pc = rig.machine->cpu().PC();
    EXPECT_TRUE(pc >= 0xe01f && pc <= 0xe021); // Back in the JMP loop at $E01F.
}

TEST_CASE("Integration: mapper acknowledgement does not clear a still-asserted APU IRQ") {
    IrqRig rig;
    rig.apu->irq = true; // Pending from reset; masked until CLI.
    rig.ticks(400);
    const auto spinning = rig.counter();
    EXPECT_GT(spinning, 2); // Handler re-entered: APU level survives mapper ack.
    EXPECT_TRUE(!rig.machine->cartridge().irqPending());
    rig.apu->irq = false;
    rig.ticks(40);
    const auto settled = rig.counter();
    rig.ticks(400);
    EXPECT_EQ(rig.counter(), settled);
}

TEST_SUIT_END
