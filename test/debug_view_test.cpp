#include "debug_view.h"
#include "emulator_session.h"
#include "mls-unit-test/unittest.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using namespace matnes;
using namespace matnes::debugview;

std::vector<uint8_t> exampleRom() {
    std::ifstream file(MATNES_EXAMPLE_ROM, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// A counter at $20 that increases every picture, a constant at $21 = 7 and a
// decreasing value at $22, driven by NMI (hand-assembled NROM).
cartrige::RomData counterRom() {
    const std::vector<uint8_t> code = {
        0xa9, 0x07, 0x85, 0x21,       // LDA #7; STA $21
        0xa9, 0x80, 0x8d, 0x00, 0x20, // NMI on
        0x4c, 0x09, 0xc0,             // JMP *
    };
    const std::vector<uint8_t> nmi = {0xe6, 0x20, 0xc6, 0x22, 0x40}; // INC $20; DEC $22; RTI
    cartrige::RomData rom;
    rom.progRomData.assign(cartrige::romUnits, 0);
    for (std::size_t i = 0; i < code.size(); ++i) rom.progRomData[i] = static_cast<char>(code[i]);
    for (std::size_t i = 0; i < nmi.size(); ++i) rom.progRomData[0x100 + i] = static_cast<char>(nmi[i]);
    rom.progRomData[0x3ffa] = 0x00;
    rom.progRomData[0x3ffb] = static_cast<char>(0xc1);
    rom.progRomData[0x3ffc] = 0x00;
    rom.progRomData[0x3ffd] = static_cast<char>(0xc0);
    return rom;
}
}

TEST_SUIT_BEGIN(DebugView)

TEST_CASE("Panels read through peek only: no clocks advance and no bus access happens") {
    EmulatorSession session;
    ASSERT_TRUE(session.load(exampleRom()));
    ASSERT_TRUE(session.stepPicture());
    const Machine &machine = *session.machine();
    const auto &ppu = dynamic_cast<const NesPpu &>(machine.ppuClock());
    const MachineClocks before = machine.clocks();
    const uint8_t openBus = machine.openBus();
    const std::string cpu = cpuText(machine);
    EXPECT_TRUE(cpu.find("PC:$C127") != std::string::npos || cpu.find("PC:$C12") != std::string::npos);
    EXPECT_TRUE(ppuText(ppu).find("CTRL:$00") != std::string::npos);
    EXPECT_EQ(oamText(ppu).size(), 64u * 20u); // "00: Y00 T00 A00 X00\n"
    EXPECT_TRUE(mapperText(machine).find("NROM-128") != std::string::npos);
    EXPECT_TRUE(apuText(machine).find("PULSE1") != std::string::npos);
    EXPECT_EQ(patternTables(ppu, 0).rgba.size(), 256u * 128u * 4u);
    EXPECT_EQ(nametables(ppu).width, 512);
    EXPECT_EQ(paletteSwatches(ppu).height, 32);
    EXPECT_EQ(readRam(machine)[0x10], 0x42);
    EXPECT_EQ(machine.clocks().cpuCycles, before.cpuCycles);
    EXPECT_EQ(machine.clocks().ppuDots, before.ppuDots);
    EXPECT_EQ(machine.openBus(), openBus);
}

TEST_CASE("RAM hex view marks bytes changed since the previous snapshot") {
    Ram before{}, now{};
    now[0x12] = 0xab;
    const std::string text = ramText(now, &before, 0x10, 16);
    EXPECT_EQ(text, "0010: 00  00 [AB] 00  00  00  00  00  00  00  00  00  00  00  00  00 \n");
    EXPECT_EQ(ramText(now, nullptr, 0x10, 4), "0010: 00  00  AB  00 \n");
}

TEST_CASE("RAM search narrows to the increasing counter and a lock holds a value between pictures") {
    EmulatorSession session;
    session.setDebugging(true);
    ASSERT_TRUE(session.load(counterRom()));
    for (int i = 0; i < 3; ++i) session.stepPicture();
    auto &search = session.ramSearch();
    search.start(readRam(*session.machine()));
    session.stepPicture();
    search.filter(readRam(*session.machine()), RamSearch::Filter::Increased);
    session.stepPicture();
    search.filter(readRam(*session.machine()), RamSearch::Filter::Increased);
    ASSERT_TRUE(search.candidates().size() == 1u);
    EXPECT_EQ(search.candidates()[0], 0x20);

    search.start(readRam(*session.machine()));
    session.stepPicture();
    search.filter(readRam(*session.machine()), RamSearch::Filter::Decreased);
    EXPECT_TRUE(search.candidates() == std::vector<uint16_t>{0x22});
    search.start(readRam(*session.machine()));
    search.filter(readRam(*session.machine()), RamSearch::Filter::Equals, 7);
    EXPECT_TRUE(std::find(search.candidates().begin(), search.candidates().end(), 0x21) != search.candidates().end());

    // "changed since last picture" uses the session's per-picture snapshot.
    EXPECT_TRUE(session.previousRam()[0x20] + 1 == readRam(*session.machine())[0x20]);

    search.lock(0x20, 0x55);
    session.stepPicture();
    EXPECT_EQ(session.machine()->peek(0x20).value(), 0x55);
    session.stepPicture();
    EXPECT_EQ(session.machine()->peek(0x20).value(), 0x55);
    search.unlock(0x20);
    session.stepPicture();
    EXPECT_EQ(session.machine()->peek(0x20).value(), 0x56);
    EXPECT_TRUE(parseFilter("increased") == RamSearch::Filter::Increased && !parseFilter("bigger"));
}

TEST_CASE("Single instruction steps stop at the next boundary") {
    EmulatorSession session;
    ASSERT_TRUE(session.load(counterRom()));
    EXPECT_EQ(session.machine()->cpu().PC(), 0xc000);
    ASSERT_TRUE(session.stepInstruction());
    EXPECT_EQ(session.machine()->cpu().PC(), 0xc002); // LDA #7 done.
    ASSERT_TRUE(session.stepInstruction());
    EXPECT_EQ(session.machine()->cpu().PC(), 0xc004);
    EXPECT_EQ(session.machine()->peek(0x21).value(), 7);
}

TEST_CASE("The scroll window is outlined in the nametable view and text renders with the own font") {
    EmulatorSession session;
    ASSERT_TRUE(session.load(exampleRom()));
    const auto &ppu = dynamic_cast<const NesPpu &>(session.machine()->ppuClock());
    const Image image = nametables(ppu); // t = 0: window at (0,0)..(255,239).
    const auto red = [&](int x, int y) {
        const auto o = static_cast<std::size_t>((y * image.width + x) * 4);
        return image.rgba[o] == 255 && image.rgba[o + 1] == 40;
    };
    EXPECT_TRUE(red(0, 0) && red(255, 100) && red(100, 239));
    EXPECT_TRUE(!red(256, 100));
    Image text(20, 8);
    drawText(text, 0, 0, "1", {255, 255, 255, 255});
    EXPECT_EQ(text.rgba[(0 * 20 + 2) * 4], 255); // Top of the '1' stem at column 2.
    EXPECT_EQ(text.rgba[(0 * 20 + 0) * 4], 0);
}

TEST_SUIT_END
