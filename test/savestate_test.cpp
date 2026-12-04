#include "apu2a03.h"
#include "assembler_rom.h"
#include "chr_tiles.h"
#include "mls-unit-test/unittest.h"
#include "nes_ppu.h"
#include "savestate.h"

#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <sstream>

namespace {
using namespace matnes;
constexpr uint64_t frameBudget = 2 * 33248;

std::string readFile(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

// Project ROMs built from source inside the test (no dependency on targets).
cartrige::RomData rostbitRom() {
    NromLayout layout;
    layout.prgKiB = 32;
    layout.verticalMirroring = true;
    layout.chrData = encodeChr(decodeIndexedPng(readFile(MATNES_SOURCE_DIR "/examples/game/art/rostbit.png")));
    return buildNrom(assembleFile(MATNES_SOURCE_DIR "/examples/game/rostbit.asm", 0x8000), layout);
}
cartrige::RomData tromApuRom() { return buildNromAssembly(assembleFile(MATNES_SOURCE_DIR "/examples/tests/apu.asm")); }

// Synthetic FME-7 board: the fixed bank arms a cycle IRQ whose handler counts
// frames in $10, switches PRG/CHR banks and re-arms. Exercises mapper state.
cartrige::RomData fme7Rom() {
    std::istringstream source(R"(
.org $E000
reset:
    SEI
    LDX #$FF
    TXS
    LDA #$0E
    STA $8000
    LDA #$00
    STA $A000
    LDA #$0F
    STA $8000
    LDA #$10
    STA $A000
    LDA #$0D
    STA $8000
    LDA #$81
    STA $A000
    LDA #$88
    STA $2000
    CLI
loop:
    INC $11
    JMP loop
irq:
    INC $10
    LDA #$09
    STA $8000
    LDA $10
    AND #$03
    STA $A000
    LDA #$00
    STA $8000
    LDA $10
    STA $A000
    LDA #$0D
    STA $8000
    LDA #$81
    STA $A000
    LDA $8000
    STA $12
nmi:
    RTI
.org $FFFA
.word nmi, reset, irq
)");
    const auto image = assembleProgram(source);
    cartrige::RomData rom;
    rom.header.flags6 = 0x50;
    rom.header.flags7 = 0x40;
    for (unsigned bank = 0; bank < 4; ++bank) rom.progRomData.append(8192, static_cast<char>(bank));
    for (unsigned bank = 0; bank < 16; ++bank) rom.charRomData.append(1024, static_cast<char>(bank * 3));
    for (const auto &[address, value] : image.bytes) rom.progRomData[3 * 8192 + (address - 0xe000)] = static_cast<char>(value);
    return rom;
}
std::unique_ptr<Machine> fme7Machine() {
    auto cartridge = std::make_unique<Cartridge>(fme7Rom(), ExplicitProfile{BoardType::Fme7, Region::Ntsc});
    return std::make_unique<Machine>(std::move(cartridge), std::make_unique<NesPpu>(), std::make_unique<Apu2A03>());
}

// Button schedule relative to the run start, so replays see identical input.
using Input = std::function<uint8_t(uint64_t frame)>;
void runFrames(Machine &machine, uint64_t frames, const Input &input, uint64_t firstFrame = 0) {
    for (uint64_t i = 0; i < frames; ++i) {
        machine.setButtons(0, input ? input(firstFrame + i) : 0);
        if (!machine.runUntilFrame(frameBudget)) throw std::runtime_error("no frame");
    }
}

// Run N, save, run M -> hash; load into the same and a fresh machine, run the
// same M -> identical hash. Also stop mid-frame (odd cycle count) once.
void checkDeterminism(const std::function<std::unique_ptr<Machine>()> &make, uint64_t n, uint64_t m,
                      const Input &input, bool &ok) {
    ok = false;
    auto machine = make();
    runFrames(*machine, n, input);
    for (int i = 0; i < 1234; ++i) machine->tickCpuCycle(); // Mid-frame, mid-instruction.
    const auto state = saveMachineState(*machine);
    runFrames(*machine, m, input, n);
    const auto expected = machineHash(*machine);
    const auto expectedState = saveMachineState(*machine);

    loadMachineState(*machine, state);
    runFrames(*machine, m, input, n);
    if (machineHash(*machine) != expected || saveMachineState(*machine) != expectedState) return;

    auto fresh = make();
    loadMachineState(*fresh, state);
    runFrames(*fresh, m, input, n);
    if (machineHash(*fresh) != expected || saveMachineState(*fresh) != expectedState) return;
    ok = true;
}

uint8_t rostbitInput(uint64_t frame) {
    if (frame >= 10 && frame < 12) return button::start;
    uint8_t mask = frame >= 20 ? button::right : 0;
    if ((frame % 50) >= 30 && (frame % 50) < 45) mask |= button::a;
    return mask;
}
} // namespace

TEST_SUIT_BEGIN(Savestate)

TEST_CASE("Rostbit: save, run M frames, load and rerun gives the same RAM and picture hash") {
    bool ok = false;
    checkDeterminism([] { return std::make_unique<Machine>(rostbitRom()); }, 40, 80, rostbitInput, ok);
    EXPECT_TRUE(ok);
}

TEST_CASE("Rostbit in PAL and the TROM apu program are deterministic across a load") {
    bool ok = false;
    checkDeterminism([] { return std::make_unique<Machine>(rostbitRom(), Region::Pal); }, 30, 60, rostbitInput, ok);
    EXPECT_TRUE(ok);
    checkDeterminism([] { return std::make_unique<Machine>(tromApuRom()); }, 20, 40, nullptr, ok);
    EXPECT_TRUE(ok);
}

TEST_CASE("FME-7 banks and IRQ counter survive a savestate") {
    bool ok = false;
    checkDeterminism(fme7Machine, 3, 6, nullptr, ok);
    EXPECT_TRUE(ok);
    auto machine = fme7Machine();
    runFrames(*machine, 4, nullptr);
    EXPECT_GT(machine->peek(0x10).value(), 3); // The IRQ really ran.
}

TEST_CASE("Saving and loading five times in a row changes nothing") {
    auto machine = std::make_unique<Machine>(rostbitRom());
    runFrames(*machine, 50, rostbitInput);
    const auto state = saveMachineState(*machine);
    const auto hash = machineHash(*machine);
    for (int i = 0; i < 5; ++i) {
        loadMachineState(*machine, state);
        EXPECT_TRUE(saveMachineState(*machine) == state);
        EXPECT_EQ(machineHash(*machine), hash);
    }
    const auto info = inspectSavestate(state);
    EXPECT_EQ(info.version, savestateVersion);
    EXPECT_EQ(info.romCrc, prgChrCrc32(machine->cartridge().rom()));
    EXPECT_EQ(info.sections.size(), 6u);
    EXPECT_EQ(info.sections[0].first, std::string("CPU "));
    EXPECT_EQ(info.sections[0].second, 2092u); // 43 bytes of CPU state, open bus and 2 KiB RAM.
}

TEST_CASE("Wrong ROM, region, version or corrupt data fail and leave the machine untouched") {
    auto machine = std::make_unique<Machine>(rostbitRom());
    runFrames(*machine, 30, rostbitInput);
    const auto before = saveMachineState(*machine);
    const auto expectError = [&](const std::string &state, const std::string &reason) {
        std::string message;
        try { loadMachineState(*machine, state); } catch (const StateError &error) { message = error.what(); }
        EXPECT_TRUE(message.find(reason) != std::string::npos);
        EXPECT_TRUE(saveMachineState(*machine) == before);
    };
    auto other = std::make_unique<Machine>(tromApuRom());
    expectError(saveMachineState(*other), "another ROM");
    auto pal = std::make_unique<Machine>(rostbitRom(), Region::Pal);
    expectError(saveMachineState(*pal), "pal machine");
    auto version = before;
    version[4] = 9;
    expectError(version, "format version 9");
    expectError("JUNK", "not a matnes savestate");
    expectError(before.substr(0, before.size() / 2), "ends early");
    expectError(before + "x", "trailing data");
    // Corrupt the PPU raster line inside an otherwise valid file: the CPU and
    // machine sections load first, then the rollback must undo them.
    auto corrupt = before;
    const auto ppu = corrupt.find("PPU ");
    const std::size_t scanline = ppu + 8 + 2 + 2 + 1 + 1 + 6 + 8 * 8 + 256 + 32 + 2048 + 4 + 1; // 8 * 8: latch decay stamps.
    corrupt[scanline + 3] = 0x40;
    expectError(corrupt, "raster position");
}

TEST_CASE("Older formats 4 and 5 still load: the old build's hash after 30 more pictures, then a v7 round trip") {
    // test/data/ram-smoke-v{4,5}.mnss were saved after 30 pictures of
    // web/examples/ram-smoke.nes by builds that wrote formats 4 and 5
    // (commits before e794159 and bf17bf8); both of those builds reported
    // hash C49A9ADF8C614267 after loading and running 30 more pictures.
    // Missing fields get defaults: no $2007 read in flight (4), PPU latch
    // bits just driven (4, 5), the CPU's APU IRQ level from the APU (4-6).
    const auto rom = readFile(MATNES_SOURCE_DIR "/web/examples/ram-smoke.nes");
    for (const char *name : {"ram-smoke-v4.mnss", "ram-smoke-v5.mnss"}) {
        const auto state = readFile(std::string(MATNES_SOURCE_DIR "/test/data/") + name);
        const auto info = inspectSavestate(state);
        EXPECT_TRUE(info.version == 4 || info.version == 5);
        std::istringstream romStream(rom, std::ios::binary);
        Machine machine(cartrige::loadRom(romStream));
        loadMachineState(machine, state);
        EXPECT_EQ(machine.ppuClock().frameNumber(), 30u);
        for (int i = 0; i < 30; ++i) ASSERT_TRUE(machine.runUntilFrame(2 * 33248));
        EXPECT_EQ(machineHash(machine), 0xC49A9ADF8C614267ull);
        const std::string current = saveMachineState(machine);
        EXPECT_EQ(inspectSavestate(current).version, savestateVersion);
        std::istringstream romStream2(rom, std::ios::binary);
        Machine other(cartrige::loadRom(romStream2));
        loadMachineState(other, current);
        EXPECT_EQ(machineHash(other), machineHash(machine));
    }
    // Formats outside 4..current are refused with a clear message.
    auto tooOld = readFile(MATNES_SOURCE_DIR "/test/data/ram-smoke-v4.mnss");
    tooOld[4] = 3;
    std::istringstream romStream(rom, std::ios::binary);
    Machine machine(cartrige::loadRom(romStream));
    EXPECT_THROW(loadMachineState(machine, tooOld), StateError);
}

TEST_SUIT_END
