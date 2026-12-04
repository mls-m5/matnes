#include "machine.h"
#include "mls-unit-test/unittest.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace {
using namespace matnes;

// The decoder tables the machine itself uses.
static_assert(cpuReadOwner(0x4017) == CpuPort::Controller); // Never the APU frame counter.
static_assert(cpuWriteOwner(0x4017) == CpuPort::ApuRegister);
static_assert(cpuReadOwner(0x4016) == CpuPort::Controller && cpuWriteOwner(0x4016) == CpuPort::ControllerStrobe);
static_assert(cpuReadOwner(0x4015) == CpuPort::ApuStatus && cpuWriteOwner(0x4015) == CpuPort::ApuRegister);
static_assert(cpuWriteOwner(0x4014) == CpuPort::OamDma && cpuReadOwner(0x4014) == CpuPort::None);
static_assert(cpuWriteOwner(0x4000) == CpuPort::ApuRegister && cpuReadOwner(0x4000) == CpuPort::None);
static_assert(cpuWriteOwner(0x4013) == CpuPort::ApuRegister && cpuReadOwner(0x4013) == CpuPort::None);
static_assert(cpuWriteOwner(0x4018) == CpuPort::None && cpuReadOwner(0x401f) == CpuPort::None);
static_assert(cpuReadOwner(0x4020) == CpuPort::Cartridge && cpuWriteOwner(0xffff) == CpuPort::Cartridge);
static_assert(cpuReadOwner(0x1fff) == CpuPort::None); // RAM belongs to Bus itself.
static_assert(cpuReadOwner(0x2000) == CpuPort::PpuRegister && cpuWriteOwner(0x3fff) == CpuPort::PpuRegister);
static_assert(ppuRegisterIndex(0x2008) == 0 && ppuRegisterIndex(0x3fff) == 7 && ppuRegisterIndex(0x2002) == 2);

// Bare Bus: unanswered reads return the last driven value; RAM is mirrored.
static_assert([] {
    Bus bus;
    bus.write(0x0001, 0x77);
    if (bus.read(0x5000) != 0x77) return false; // Open bus = last write.
    if (bus.read(0x0002) != 0x00) return false; // RAM drives zero...
    if (bus.read(0x5000) != 0x00) return false; // ...and that becomes open bus.
    bus.write(0x0800, 0x42);
    return bus.read(0x0000) == 0x42 && bus.read(0x1800) == 0x42 && bus.peek(0x5000) == std::nullopt;
}());

class PpuPorts final : public IPpu {
public:
    void clockDot(Cartridge &) override {}
    bool nmiAsserted() const override { return false; }
    uint64_t frameNumber() const override { return 0; }
    void writeRegister(uint8_t index, uint8_t value) override { writes.push_back({index, value}); }
    uint8_t readRegister(uint8_t index) override { reads.push_back(index); return 0x9a; }
    std::optional<uint8_t> peekRegister(uint8_t) const override { return 0x9a; }
    std::vector<PortWrite> writes;
    std::vector<uint8_t> reads;
};
class ApuPorts final : public IApu {
public:
    void clockCpu() override {}
    bool irqPending() const override { return false; }
    void writeRegister(uint16_t address, uint8_t value) override { writes.push_back({address, value}); }
    uint8_t readStatus() override { ++statusReads; return 0xff; }
    uint8_t peekStatus() const override { return 0xff; }
    std::vector<PortWrite> writes;
    unsigned statusReads = 0;
};
class Pads final : public IControllerPorts {
public:
    void writeStrobe(uint8_t value) override { strobes.push_back(value); }
    uint8_t read(unsigned port) override { reads.push_back(port); return 0xff; } // Upper bits must be masked.
    uint8_t peek(unsigned) const override { return 0xff; }
    void setButtons(unsigned, uint8_t) override {}
    std::vector<uint8_t> strobes;
    std::vector<unsigned> reads;
};

// Hand-assembled program at $C000 (NROM16, also visible at $8000).
const std::vector<uint8_t> program = {
    0xa9, 0x80, 0x8d, 0x08, 0x20, // LDA #$80; STA $2008  -> PPU register 0
    0xa9, 0x07, 0x8d, 0xff, 0x3f, // LDA #$07; STA $3FFF  -> PPU register 7
    0xad, 0x02, 0x20, 0x85, 0x10, // LDA $2002; STA $10
    0xad, 0x17, 0x40, 0x85, 0x11, // LDA $4017; STA $11   -> controller port 1 only
    0xad, 0x16, 0x40, 0x85, 0x12, // LDA $4016; STA $12
    0xad, 0x15, 0x40, 0x85, 0x13, // LDA $4015; STA $13
    0xad, 0x00, 0x50, 0x85, 0x14, // LDA $5000; STA $14   -> nobody: open bus
    0xad, 0x14, 0x40, 0x85, 0x15, // LDA $4014; STA $15   -> write-only port: open bus
    0xa9, 0x2a, 0x8d, 0x00, 0x08, // LDA #$2A; STA $0800  -> RAM mirror of $0000
    0x8d, 0x17, 0x40,             // STA $4017            -> APU frame counter
    0x8d, 0x14, 0x40,             // STA $4014            -> OAM DMA page
    0x8d, 0x16, 0x40,             // STA $4016            -> strobe
    0x8d, 0x13, 0x40,             // STA $4013            -> APU
    0x8d, 0x18, 0x40,             // STA $4018            -> nobody
    0x4c, 0x3c, 0xc0,             // JMP $C03C
};
constexpr uint16_t endLoop = 0xc03c;

struct Rig {
    PpuPorts *ppu = nullptr;
    ApuPorts *apu = nullptr;
    Pads *pads = nullptr;
    std::unique_ptr<Machine> machine;
    Rig() {
        cartrige::RomData rom;
        rom.progRomData.assign(cartrige::romUnits, 0);
        for (std::size_t i = 0; i < program.size(); ++i) rom.progRomData[i] = static_cast<char>(program[i]);
        rom.progRomData[0x3ffc] = 0x00;
        rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
        auto p = std::make_unique<PpuPorts>();
        auto a = std::make_unique<ApuPorts>();
        auto c = std::make_unique<Pads>();
        ppu = p.get();
        apu = a.get();
        pads = c.get();
        machine = std::make_unique<Machine>(std::make_unique<Cartridge>(std::move(rom)), std::move(p), std::move(a),
                                            std::move(c));
    }
    bool runToEnd() {
        for (unsigned cycle = 0; cycle < 1200; ++cycle) { // Includes a 513/514-cycle OAM DMA.
            if (machine->cpu().PC() == endLoop && machine->instructionTrace()) return true;
            machine->tickCpuCycle();
        }
        return false;
    }
};
}

TEST_SUIT_BEGIN(CpuIoMap)

TEST_CASE("CPU accesses reach exactly one owner per address and direction") {
    Rig rig;
    ASSERT_TRUE(rig.runToEnd());
    // $2008 is PPUCTRL, $3FFF register 7; then OAM DMA from page $2A writes $2004 256 times.
    ASSERT_TRUE(rig.ppu->writes.size() == 258u);
    EXPECT_TRUE((rig.ppu->writes[0] == PortWrite{0, 0x80}));
    EXPECT_TRUE((rig.ppu->writes[1] == PortWrite{7, 0x07}));
    EXPECT_TRUE(std::all_of(rig.ppu->writes.begin() + 2, rig.ppu->writes.end(),
                            [](const PortWrite &w) { return w.address == 4; }));
    EXPECT_EQ(rig.machine->oamDmaTransfers(), 1u);
    // LDA $2002, then the DMA's 256 gets from $2A00..2AFF (PPU registers, mirrored).
    ASSERT_TRUE(rig.ppu->reads.size() == 257u);
    EXPECT_EQ(rig.ppu->reads[0], 2);
    EXPECT_EQ(rig.ppu->reads[1], 0);
    EXPECT_EQ(rig.ppu->reads[256], 7);
    EXPECT_TRUE((rig.pads->reads == std::vector<unsigned>{1, 0}));
    EXPECT_TRUE((rig.pads->strobes == std::vector<uint8_t>{0x2a}));
    EXPECT_EQ(rig.apu->statusReads, 1u); // Only $4015; the $4017 read never reached the APU.
    EXPECT_TRUE((rig.apu->writes == std::vector<PortWrite>{{0x4017, 0x2a}, {0x4013, 0x2a}}));
    EXPECT_EQ(rig.machine->pendingOamDmaPage().value(), 0x2a);
    EXPECT_EQ(rig.machine->peek(0x0000).value(), 0x2a); // $0800 mirrors $0000.
    EXPECT_EQ(rig.machine->peek(0x1800).value(), 0x2a);
}

TEST_CASE("Partially driven and unanswered reads take the last driven bus value") {
    Rig rig;
    ASSERT_TRUE(rig.runToEnd());
    EXPECT_EQ(rig.machine->peek(0x10).value(), 0x9a); // PPU drives all eight lines.
    // LDA $401x: the last driven value is the operand's high byte $40.
    EXPECT_EQ(rig.machine->peek(0x11).value(), 0x5f); // D0..D4 from the port, D5..D7 = $40.
    EXPECT_EQ(rig.machine->peek(0x12).value(), 0x5f);
    EXPECT_EQ(rig.machine->peek(0x13).value(), 0xdf); // $4015 bit 5 is open bus (0 in $40).
    EXPECT_EQ(rig.machine->peek(0x14).value(), 0x50); // LDA $5000 reads back $50.
    EXPECT_EQ(rig.machine->peek(0x15).value(), 0x40); // Reading write-only $4014.
}

TEST_CASE("peek decodes registers without touching any port or the open bus") {
    Rig rig;
    const uint8_t before = rig.machine->openBus();
    EXPECT_EQ(rig.machine->peek(0x2002).value(), 0x9a);
    EXPECT_EQ(rig.machine->peek(0x3ffa).value(), 0x9a);
    EXPECT_TRUE(rig.machine->peek(0x4016).has_value());
    EXPECT_TRUE(rig.machine->peek(0x4015).has_value());
    EXPECT_TRUE(!rig.machine->peek(0x4017 + 1));
    EXPECT_TRUE(!rig.machine->peek(0x5000));
    EXPECT_TRUE(rig.ppu->reads.empty());
    EXPECT_TRUE(rig.pads->reads.empty());
    EXPECT_EQ(rig.apu->statusReads, 0u);
    EXPECT_EQ(rig.machine->openBus(), before);
    EXPECT_TRUE(!rig.machine->pendingOamDmaPage());
}

TEST_SUIT_END
