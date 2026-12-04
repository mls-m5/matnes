#include "assembler_rom.h"
#include "machine.h"
#include "nes_ppu.h"
#include "mls-unit-test/unittest.h"

#include <array>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using namespace matnes;

std::vector<uint8_t> readBits(StandardControllers &pads, unsigned port, unsigned count) {
    std::vector<uint8_t> bits;
    for (unsigned i = 0; i < count; ++i) bits.push_back(pads.read(port));
    return bits;
}

cartrige::RomData nrom(const std::vector<uint8_t> &code) {
    cartrige::RomData rom;
    rom.progRomData.assign(cartrige::romUnits, 0);
    for (std::size_t i = 0; i < code.size(); ++i) rom.progRomData[i] = static_cast<char>(code[i]);
    rom.progRomData[0x3ffc] = 0x00;
    rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
    return rom;
}
}

// Replays a fixed button sequence on the TROM controller program; picture k
// is the k-th published frame, buttons are set before emulating it.
struct Replay {
    std::array<uint8_t, 4> ram{};
    std::unique_ptr<Machine> machine;
    const NesPpu *ppu = nullptr;
};
Replay replayController(Region region) {
    std::ifstream source(MATNES_TROM_CONTROLLER);
    Replay replay;
    replay.machine = std::make_unique<Machine>(assembleNrom(source), region);
    replay.ppu = &dynamic_cast<const NesPpu &>(replay.machine->ppuClock());
    for (unsigned frame = 1; frame <= 60; ++frame) {
        uint8_t pad1 = 0, pad2 = 0;
        if (frame >= 11 && frame <= 40) pad1 = button::b;
        if (frame >= 50) {
            pad1 = button::a | button::up;
            pad2 = button::start | button::right;
        }
        replay.machine->setButtons(0, pad1);
        replay.machine->setButtons(1, pad2);
        if (!replay.machine->runUntilFrame(80000)) throw std::runtime_error("no frame");
    }
    for (uint16_t i = 0; i < 4; ++i) replay.ram[i] = replay.machine->peek(static_cast<uint16_t>(0x10 + i)).value();
    return replay;
}

TEST_SUIT_BEGIN(Controller)

TEST_CASE("B+Start latched on strobe high->low shift out 0,1,0,1,0,0,0,0 then 1, even if released") {
    StandardControllers pads;
    pads.setButtons(0, button::b | button::start);
    pads.writeStrobe(1);
    pads.writeStrobe(0);
    pads.setButtons(0, 0); // Released after the latch: no effect on this read-out.
    EXPECT_TRUE((readBits(pads, 0, 9) == std::vector<uint8_t>{0, 1, 0, 1, 0, 0, 0, 0, 1}));
    EXPECT_EQ(pads.read(0), 1);
}

TEST_CASE("While strobe is high every read returns the current A button") {
    StandardControllers pads;
    pads.writeStrobe(1);
    EXPECT_TRUE((readBits(pads, 0, 3) == std::vector<uint8_t>{0, 0, 0}));
    pads.setButtons(0, button::a);
    EXPECT_TRUE((readBits(pads, 0, 3) == std::vector<uint8_t>{1, 1, 1}));
    EXPECT_EQ(pads.peek(0), 1);
}

TEST_CASE("Ports are independent and peek never shifts") {
    StandardControllers pads;
    pads.setButtons(0, button::right);
    pads.setButtons(1, button::a | button::up);
    pads.writeStrobe(1);
    pads.writeStrobe(0);
    EXPECT_EQ(pads.peek(1), 1);
    EXPECT_EQ(pads.peek(1), 1);
    EXPECT_TRUE((readBits(pads, 1, 8) == std::vector<uint8_t>{1, 0, 0, 0, 1, 0, 0, 0}));
    EXPECT_TRUE((readBits(pads, 0, 8) == std::vector<uint8_t>{0, 0, 0, 0, 0, 0, 0, 1}));
}

TEST_CASE("Through the CPU bus: $4016 strobe, eight $4016 reads with open-bus upper bits") {
    // LDA #1; STA $4016; LDA #0; STA $4016; then LDA $4016 / STA $10,X eight times.
    std::vector<uint8_t> code = {0xa9, 0x01, 0x8d, 0x16, 0x40, 0xa9, 0x00, 0x8d, 0x16, 0x40, 0xa2, 0x00};
    const std::vector<uint8_t> loop = {0xad, 0x16, 0x40, 0x95, 0x10, 0xe8, 0xe0, 0x08, 0xd0, 0xf6}; // at $C00C
    code.insert(code.end(), loop.begin(), loop.end());
    code.insert(code.end(), {0x4c, 0x16, 0xc0}); // JMP $C016
    Machine machine(nrom(code));
    machine.setButtons(0, button::b | button::start);
    for (int i = 0; i < 400; ++i) machine.tickCpuCycle();
    const std::vector<uint8_t> expected = {0x40, 0x41, 0x40, 0x41, 0x40, 0x40, 0x40, 0x40};
    for (uint16_t i = 0; i < 8; ++i) EXPECT_EQ(machine.peek(static_cast<uint16_t>(0x10 + i)).value(), expected[i]);
}

TEST_CASE("TROM controller: a recorded button sequence gives the same RAM and pixels in NTSC and PAL") {
    for (Region region : {Region::Ntsc, Region::Pal}) {
        const Replay r = replayController(region);
        EXPECT_EQ(r.ram[0], 0x88);              // Pad 1: A (bit 7) + Up (bit 3).
        EXPECT_EQ(r.ram[1], 0x11);              // Pad 2: Start (bit 4) + Right (bit 0).
        EXPECT_TRUE(r.ram[2] >= 55 && r.ram[2] <= 58); // One NMI per frame once enabled.
        EXPECT_EQ(r.ram[3], 150);               // 120 + one pixel for each of 30 B frames.
        EXPECT_EQ(r.ppu->completedIndex(150, 151), 0x27); // Sprite (OAM Y 150 -> line 151).
        EXPECT_EQ(r.ppu->completedIndex(149, 151), 0x0f);
        EXPECT_EQ(r.ppu->completedIndex(64, 72), 0x2a);   // P1 A: ON.
        EXPECT_EQ(r.ppu->completedIndex(88, 72), 0x10);   // P1 B: OFF box edge.
        EXPECT_EQ(r.ppu->completedIndex(160, 72), 0x2a);  // P1 Up.
        EXPECT_EQ(r.ppu->completedIndex(136, 104), 0x2a); // P2 Start.
        EXPECT_EQ(r.ppu->completedIndex(232, 104), 0x2a); // P2 Right.
        EXPECT_EQ(r.ppu->completedIndex(64, 104), 0x10);  // P2 A: OFF.
    }
}

TEST_CASE("Power-on: reads before any strobe give eight 0s, then 1s (cpu_exec_space_apu runs code from $4016)") {
    StandardControllers pads;
    for (int i = 0; i < 8; ++i) EXPECT_EQ(static_cast<int>(pads.read(0)), 0);
    EXPECT_EQ(static_cast<int>(pads.read(0)), 1);
    EXPECT_EQ(static_cast<int>(pads.read(1)), 0);
}

TEST_SUIT_END
