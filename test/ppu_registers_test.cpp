#include "machine.h"
#include "mls-unit-test/unittest.h"
#include "nes_ppu.h"
#include "state_io.h"

#include <memory>
#include <utility>
#include <vector>

namespace {
using namespace matnes;

// Palette mirrors: $3F10/14/18/1C -> $3F00/04/08/0C, everything else distinct.
static_assert(paletteIndex(0x3f10) == 0x00 && paletteIndex(0x3f14) == 0x04);
static_assert(paletteIndex(0x3f18) == 0x08 && paletteIndex(0x3f1c) == 0x0c);
static_assert(paletteIndex(0x3f11) == 0x11 && paletteIndex(0x3f1f) == 0x1f);
static_assert(paletteIndex(0x3f20) == 0x00 && paletteIndex(0x3fff) == 0x1f);

// nesdev "PPU scrolling" worked example: $2000=0, $2005=$7D,$5E, $2006=$3D,$F0.
constexpr PpuScroll s0 = writeControl({}, 0x00);
constexpr PpuScroll s1 = writeScroll(s0, 0x7d);
static_assert(s1.t == 0x000f && s1.x == 5 && s1.w);
constexpr PpuScroll s2 = writeScroll(s1, 0x5e);
static_assert(s2.t == 0x616f && !s2.w);
constexpr PpuScroll s3 = writeAddress(s2, 0x3d);
static_assert(s3.t == 0x3d6f && s3.v == 0 && s3.w);
constexpr PpuScroll s4 = writeAddress(s3, 0xf0);
static_assert(s4.t == 0x3df0 && s4.v == 0x3df0 && !s4.w);
static_assert(writeAddress({}, 0xff).t == 0x3f00);                        // Bit 14 is cleared.
static_assert(writeControl({0, 0x7fff, 0, false}, 0x01).t == 0x77ff);   // Nametable bits only.

cartrige::RomData nrom(const std::vector<uint8_t> &code, bool verticalMirroring, bool chrRom = false) {
    cartrige::RomData rom;
    rom.header.flags6 = verticalMirroring ? 1 : 0;
    rom.progRomData.assign(cartrige::romUnits, 0);
    for (std::size_t i = 0; i < code.size(); ++i) rom.progRomData[i] = static_cast<char>(code[i]);
    rom.progRomData[0x3ffc] = 0x00;
    rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
    if (chrRom) {
        rom.charRomData.assign(8192, 0);
        rom.charRomData[0x10] = 0x77;
    }
    return rom;
}

// Hand-assembled: write $11,$22 to $2000 through PPUDATA, then read back three times.
const std::vector<uint8_t> readBackProgram = {
    0xa9, 0x20, 0x8d, 0x06, 0x20, 0xa9, 0x00, 0x8d, 0x06, 0x20, // PPUADDR = $2000
    0xa9, 0x11, 0x8d, 0x07, 0x20, 0xa9, 0x22, 0x8d, 0x07, 0x20, // PPUDATA $11, $22
    0xa9, 0x20, 0x8d, 0x06, 0x20, 0xa9, 0x00, 0x8d, 0x06, 0x20, // PPUADDR = $2000
    0xad, 0x07, 0x20, 0x85, 0x10,                               // LDA $2007; STA $10 (stale buffer)
    0xad, 0x07, 0x20, 0x85, 0x11,                               // LDA $2007; STA $11
    0xad, 0x07, 0x20, 0x85, 0x12,                               // LDA $2007; STA $12
    0x4c, 0x2d, 0xc0,                                           // JMP $C02D
};

struct Rig {
    NesPpu *ppu = nullptr;
    std::unique_ptr<Machine> machine;
    explicit Rig(cartrige::RomData rom) {
        auto p = std::make_unique<NesPpu>();
        ppu = p.get();
        machine = std::make_unique<Machine>(std::make_unique<Cartridge>(std::move(rom)), std::move(p),
                                            std::make_unique<ApuClockCounter>());
    }
    bool runTo(uint16_t pc, unsigned budget = 400) {
        for (unsigned i = 0; i < budget; ++i) {
            if (machine->cpu().PC() == pc && machine->instructionTrace()) return true;
            machine->tickCpuCycle();
        }
        return false;
    }
    // Real CPU code spends 8 CPU cycles (24 dots) on two $2006 writes; let the
    // PPU see that time so back-to-back register calls are not "double reads".
    void settle(int dots = 24) {
        auto &cartridge = const_cast<Cartridge &>(machine->cartridge());
        for (int i = 0; i < dots; ++i) ppu->clockDot(cartridge);
    }
    void frames(int count) { settle(count * 341 * 262); }
    void setAddress(uint16_t address) {
        ppu->writeRegister(6, static_cast<uint8_t>(address >> 8));
        ppu->writeRegister(6, static_cast<uint8_t>(address & 0xff));
        settle();
    }
};
}

TEST_SUIT_BEGIN(PpuRegisters)

TEST_CASE("CPU writes through PPUDATA and the second buffered read returns the $2000 value") {
    Rig rig(nrom(readBackProgram, false));
    ASSERT_TRUE(rig.runTo(0xc02d));
    EXPECT_EQ(rig.machine->peek(0x10).value(), 0x00); // First read: the old buffer.
    EXPECT_EQ(rig.machine->peek(0x11).value(), 0x11);
    EXPECT_EQ(rig.machine->peek(0x12).value(), 0x22);
    EXPECT_EQ(rig.ppu->peekVram(0x2000), 0x11);
    EXPECT_EQ(rig.ppu->peekVram(0x2001), 0x22);
    EXPECT_EQ(rig.ppu->scroll().v, 0x2003);
}

TEST_CASE("Nametables follow the mapper's physical CIRAM page and $3000 mirrors $2000") {
    Rig horizontal(nrom({0x4c, 0x00, 0xc0}, false)); // Pages [0,0,1,1].
    horizontal.setAddress(0x2005);
    horizontal.ppu->writeRegister(7, 0x5a);
    horizontal.setAddress(0x2c06);
    horizontal.ppu->writeRegister(7, 0xa5);
    EXPECT_EQ(horizontal.ppu->peekVram(0x2405), 0x5a);
    EXPECT_EQ(horizontal.ppu->peekVram(0x2805), 0x00);
    EXPECT_EQ(horizontal.ppu->peekVram(0x2806), 0xa5);
    EXPECT_EQ(horizontal.ppu->peekVram(0x3005), 0x5a);
    EXPECT_EQ(horizontal.ppu->peekVram(0x3c06), 0xa5);
    EXPECT_EQ(horizontal.ppu->ciram()[0x005], 0x5a);
    EXPECT_EQ(horizontal.ppu->ciram()[0x406], 0xa5);

    Rig vertical(nrom({0x4c, 0x00, 0xc0}, true)); // Pages [0,1,0,1].
    vertical.setAddress(0x2405);
    vertical.ppu->writeRegister(7, 0x3c);
    EXPECT_EQ(vertical.ppu->peekVram(0x2c05), 0x3c);
    EXPECT_EQ(vertical.ppu->peekVram(0x2005), 0x00);
    EXPECT_EQ(vertical.ppu->ciram()[0x405], 0x3c);
}

TEST_CASE("Palette RAM mirrors, reads without the buffer delay and refills from the nametable below") {
    Rig rig(nrom({0x4c, 0x00, 0xc0}, false));
    rig.setAddress(0x2f00);
    rig.ppu->writeRegister(7, 0x99);       // Nametable byte under $3F00.
    rig.setAddress(0x3f10);
    rig.ppu->writeRegister(7, 0x2a);       // $3F10 -> $3F00.
    rig.setAddress(0x3f04);
    rig.ppu->writeRegister(7, 0xff);       // Six bits stored.
    rig.setAddress(0x3f11);
    rig.ppu->writeRegister(7, 0x15);
    EXPECT_EQ(rig.ppu->paletteRam()[0x00], 0x2a);
    EXPECT_EQ(rig.ppu->paletteRam()[0x04], 0x3f);
    EXPECT_EQ(rig.ppu->peekVram(0x3f14), 0x3f);
    EXPECT_EQ(rig.ppu->peekVram(0x3f01), 0x00);
    EXPECT_EQ(rig.ppu->peekVram(0x3f11), 0x15);
    EXPECT_EQ(rig.ppu->peekVram(0x3f30), 0x2a); // $3F20..3FFF mirror the 32 bytes.

    rig.setAddress(0x3f00);                     // Last write $00: latch bits 7..6 are 0.
    EXPECT_EQ(rig.ppu->readRegister(7), 0x2a);  // Immediate, no stale buffer.
    EXPECT_EQ(rig.ppu->readBuffer(), 0x99);     // Buffer = nametable at $2F00.
    rig.ppu->writeRegister(1, 0x01);            // Grayscale masks palette reads.
    rig.setAddress(0x3f04);
    EXPECT_EQ(rig.ppu->readRegister(7), 0x30);
}

TEST_CASE("PPUDATA steps 1 or 32 by PPUCTRL and writes CHR-RAM but never CHR-ROM") {
    Rig ram(nrom({0x4c, 0x00, 0xc0}, false));
    ram.setAddress(0x0010);
    ram.ppu->writeRegister(7, 0x42);
    EXPECT_EQ(ram.ppu->peekVram(0x0010), 0x42);
    EXPECT_EQ(ram.ppu->scroll().v, 0x0011);
    ram.ppu->writeRegister(0, 0x04);
    ram.ppu->writeRegister(7, 0x43);
    EXPECT_EQ(ram.ppu->scroll().v, 0x0031);
    EXPECT_EQ(ram.ppu->peekVram(0x0011), 0x43);
    ram.ppu->readRegister(7);
    EXPECT_EQ(ram.ppu->scroll().v, 0x0051);

    Rig rom(nrom({0x4c, 0x00, 0xc0}, false, true));
    rom.setAddress(0x0010);
    rom.ppu->writeRegister(7, 0x01);
    EXPECT_EQ(rom.ppu->peekVram(0x0010), 0x77);
    rom.setAddress(0x0010);
    rom.ppu->readRegister(7);
    rom.settle();
    EXPECT_EQ(rom.ppu->readRegister(7), 0x77); // Buffered CHR read.
}

TEST_CASE("PPUSTATUS read clears vblank and the write latch; peek acknowledges nothing") {
    Rig rig(nrom({0x4c, 0x00, 0xc0}, false));
    rig.ppu->writeRegister(0, 0x1f);       // Latch low bits = 11111.
    rig.ppu->setStatusForTest(0xe0);
    EXPECT_EQ(rig.machine->peek(0x2002).value(), 0xff);
    EXPECT_EQ(rig.machine->peek(0x200a).value(), 0xff);
    EXPECT_EQ(rig.ppu->status(), 0xe0);
    rig.ppu->writeRegister(5, 0x08);       // First write: w = 1.
    EXPECT_TRUE(rig.ppu->scroll().w);
    EXPECT_EQ(rig.ppu->readRegister(2), 0xe8); // Low bits from the latch ($08 last).
    EXPECT_EQ(rig.ppu->status(), 0x60);     // Vblank cleared, sprite flags kept.
    EXPECT_TRUE(!rig.ppu->scroll().w);
    rig.setAddress(0x2345);                 // Starts at the first write again.
    EXPECT_EQ(rig.ppu->scroll().v, 0x2345);
}

TEST_CASE("OAM address and data wrap; write-only registers read back the PPU latch") {
    Rig rig(nrom({0x4c, 0x00, 0xc0}, false));
    rig.ppu->writeRegister(3, 0xfe);
    rig.ppu->writeRegister(4, 0x01);
    rig.ppu->writeRegister(4, 0xff);
    rig.ppu->writeRegister(4, 0x03);
    EXPECT_EQ(rig.ppu->oam()[0xfe], 0x01);
    EXPECT_EQ(rig.ppu->oam()[0xff], 0xff);
    EXPECT_EQ(rig.ppu->oam()[0x00], 0x03);
    EXPECT_EQ(rig.ppu->oamAddress(), 0x01);
    rig.ppu->writeRegister(3, 0xfe);
    EXPECT_EQ(rig.ppu->readRegister(4), 0x01);
    rig.ppu->writeRegister(3, 0x02);
    rig.ppu->writeRegister(4, 0xff);
    rig.ppu->writeRegister(3, 0x02);
    EXPECT_EQ(rig.ppu->readRegister(4), 0xe3); // Attribute bits 2..4 do not exist.
    EXPECT_EQ(rig.ppu->oamAddress(), 0x02);    // Reads do not increment.
    rig.ppu->writeRegister(0, 0x5a);
    EXPECT_EQ(rig.ppu->readRegister(0), 0x5a);
    EXPECT_EQ(rig.ppu->readRegister(5), 0x5a);
    EXPECT_EQ(rig.ppu->peekRegister(6).value(), 0x5a);
}

TEST_CASE("A $2007 read right after another returns the previous value but still refills and increments") {
    Rig rig(nrom({0x4c, 0x00, 0xc0}, false));
    rig.setAddress(0x2000);
    for (uint8_t v : {0x11, 0x22, 0x33, 0x44}) rig.ppu->writeRegister(7, v);
    rig.setAddress(0x2001);
    rig.ppu->readRegister(7);                     // Buffer = $22.
    rig.settle();
    EXPECT_EQ(rig.ppu->readRegister(7), 0x22);    // Normal: buffer, then refill $33.
    EXPECT_EQ(rig.ppu->peekRegister(7).value(), 0x22); // Within the window: same value again.
    EXPECT_EQ(rig.ppu->readRegister(7), 0x22);    // Back-to-back: stale value, refill $44 from $2003.
    EXPECT_EQ(rig.ppu->scroll().v, 0x2004);
    EXPECT_EQ(rig.ppu->readBuffer(), 0x44);
}

TEST_CASE("Latch bits decay to 0 about 600 ms after they were last driven; reads refresh only driven bits") {
    // blargg ppu_open_bus #3, #5, #7, #9 and #11.
    Rig rig(nrom({0x4c, 0x00, 0xc0}, false));
    EXPECT_EQ(rig.ppu->latchDecayFrames(), 36);
    rig.ppu->writeRegister(2, 0xff);
    rig.frames(30);
    EXPECT_EQ(rig.ppu->readRegister(0), 0xff); // Reading a write-only register refreshes nothing...
    rig.frames(8);
    EXPECT_EQ(rig.ppu->readRegister(0), 0x00); // ...so it is gone after 36 frames.
    EXPECT_EQ(rig.ppu->ioLatch(), 0x00);

    rig.ppu->writeRegister(2, 0xff);
    rig.frames(20);
    rig.ppu->setStatusForTest(0xa0);
    EXPECT_EQ(rig.ppu->readRegister(2), 0xbf); // $2002 drives bits 7..5 only.
    rig.frames(20);
    EXPECT_EQ(rig.ppu->readRegister(0), 0xa0);

    rig.setAddress(0x3f00);
    rig.ppu->writeRegister(7, 0x2a);
    rig.setAddress(0x3f00);
    rig.ppu->writeRegister(2, 0xff); // Leaves v at $3F00.
    rig.frames(20);
    EXPECT_EQ(rig.ppu->readRegister(7), 0xea); // Palette: bits 7..6 from the latch, not driven.
    rig.frames(20);
    EXPECT_EQ(rig.ppu->readRegister(0), 0x2a);

    rig.ppu->writeRegister(3, 0x02);
    rig.ppu->writeRegister(2, 0xff);
    rig.ppu->readRegister(4); // OAM byte 2 drives every bit, the missing ones as 0.
    EXPECT_EQ(rig.ppu->readRegister(0), 0x00);
}

TEST_CASE("Latch decay ages survive a savestate") {
    const auto rom = nrom({0x4c, 0x00, 0xc0}, false);
    Rig rig(rom);
    rig.frames(30);
    rig.ppu->writeRegister(1, 0x96);
    rig.frames(10);
    StateWriter out;
    rig.ppu->saveState(out);
    Rig loaded(rom);
    StateReader in(out.data());
    loaded.ppu->loadState(in);
    EXPECT_EQ(loaded.ppu->ioLatch(), 0x96); // Driven 10 frames ago, not 40.
    loaded.frames(30);
    EXPECT_EQ(loaded.ppu->ioLatch(), 0x00);
}

TEST_SUIT_END
