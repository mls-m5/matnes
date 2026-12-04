#include "cartridge.h"
#include "emulator_session.h"
#include "mapper69.h"
#include "sunsoft5b.h"
#include "mls-unit-test/unittest.h"

#include <string>
#include <vector>

namespace {
using namespace matnes;

void set(Sunsoft5bAudio &psg, uint8_t reg, uint8_t value) {
    psg.writeSelect(reg);
    psg.writeData(value);
}

// CPU cycles between output changes over `cycles` cycles.
std::vector<unsigned> toggles(Sunsoft5bAudio &psg, unsigned cycles) {
    std::vector<unsigned> at;
    float last = psg.output();
    for (unsigned i = 1; i <= cycles; ++i) {
        psg.clockCpu();
        if (psg.output() != last) at.push_back(i);
        last = psg.output();
    }
    return at;
}

cartrige::RomData fme7Rom() {
    cartrige::RomData rom;
    rom.header.flags6 = 0x90; // Mapper 69.
    rom.header.flags7 = 0x40;
    rom.header.romSize = 4;
    rom.header.chRomSize = 1;
    for (int bank = 0; bank < 8; ++bank) rom.progRomData.append(8 * 1024, static_cast<char>(bank));
    rom.charRomData.assign(8 * 1024, 0);
    return rom;
}
} // namespace

TEST_SUIT_BEGIN(Sunsoft5b)

TEST_CASE("Channel A: period 2, mixer 3E, volume 15 toggles every 32nd CPU cycle") {
    Sunsoft5bAudio psg;
    set(psg, 0, 2);
    set(psg, 1, 0);
    set(psg, 7, 0x3e);
    set(psg, 8, 15);
    const auto at = toggles(psg, 32 * 10);
    EXPECT_EQ(at.size(), 10u);
    for (std::size_t i = 1; i < at.size(); ++i) EXPECT_EQ(at[i] - at[i - 1], 32u);
    // High level is the full channel scale, low is silence.
    float high = 0.0f;
    for (int i = 0; i < 64; ++i) {
        psg.clockCpu();
        high = std::max(high, psg.output());
    }
    EXPECT_TRUE(high == Sunsoft5bAudio::channelScale);
}

TEST_CASE("Volume 0 is silent; volume steps are 3 dB; period 0 acts as 1") {
    Sunsoft5bAudio psg;
    set(psg, 7, 0x3e);
    set(psg, 8, 0);
    EXPECT_EQ(toggles(psg, 1000).size(), 0u);
    EXPECT_TRUE(psg.output() == 0.0f);
    set(psg, 7, 0x3f); // Tone and noise off: constant high at the volume.
    set(psg, 8, 13);
    const float ratio = psg.output() / Sunsoft5bAudio::channelScale;
    EXPECT_TRUE(ratio > 0.49f && ratio < 0.51f); // Two steps: -6 dB, half the amplitude.
    set(psg, 7, 0x3e);
    set(psg, 8, 15); // Period 0: like 1, a toggle every 16 cycles.
    const auto at = toggles(psg, 160);
    EXPECT_TRUE(at.size() >= 9 && at[2] - at[1] == 16u);
}

TEST_CASE("Channels B and C run separately with 12-bit periods; the phase runs while muted") {
    Sunsoft5bAudio psg;
    set(psg, 2, 0x34);
    set(psg, 3, 0xf1); // Only the low nibble counts: period $134.
    set(psg, 4, 3);
    set(psg, 5, 0);
    EXPECT_EQ(psg.tonePeriod(1), 0x134);
    EXPECT_EQ(psg.tonePeriod(2), 3);
    set(psg, 7, 0x3d); // B only.
    set(psg, 9, 15);
    auto at = toggles(psg, 16 * 0x134 * 3);
    EXPECT_TRUE(at.size() >= 2 && at[1] - at[0] == 16u * 0x134);
    set(psg, 7, 0x3b); // C only.
    set(psg, 9, 0);
    set(psg, 10, 15);
    at = toggles(psg, 16 * 3 * 6);
    EXPECT_TRUE(at.size() >= 3 && at[2] - at[1] == 48u);
    // Muted channel C (mixer bit 2 set) keeps its phase running.
    const bool before = psg.toneHigh(2);
    set(psg, 7, 0x3f);
    for (int i = 0; i < 48; ++i) psg.clockCpu();
    EXPECT_TRUE(psg.toneHigh(2) != before);
}

TEST_CASE("A select with a high nibble disables data writes") {
    Sunsoft5bAudio psg;
    set(psg, 8, 9);
    psg.writeSelect(0x18);
    psg.writeData(3);
    EXPECT_EQ(psg.reg(8), 9);
    set(psg, 8, 4);
    EXPECT_EQ(psg.reg(8), 4);
}

TEST_CASE("5B ports on the board: audio writes reach the PSG, not the PRG banks; FME-7 has no signal") {
    const auto rom = fme7Rom();
    Fme7Mapper board(rom, 8 * 1024, true);
    Fme7Mapper plain(rom, 8 * 1024, false);
    for (auto *mapper : {&board, &plain}) {
        mapper->write(0xc000, 7);
        mapper->write(0xe000, 0x3e);
        mapper->write(0xc000, 8);
        mapper->write(0xe000, 15);
        mapper->write(0xc000, 0);
        mapper->write(0xe000, 1);
        EXPECT_EQ(mapper->peek(0xe000).value(), 7); // Fixed last bank unchanged.
        EXPECT_EQ(mapper->peek(0xc000).value(), 0);
    }
    float boardPeak = 0.0f, plainPeak = 0.0f;
    for (int i = 0; i < 200; ++i) {
        board.clockCpu();
        plain.clockCpu();
        boardPeak = std::max(boardPeak, board.expansionAudio());
        plainPeak = std::max(plainPeak, plain.expansionAudio());
    }
    EXPECT_TRUE(boardPeak > 0.1f);
    EXPECT_TRUE(plainPeak == 0.0f);
    EXPECT_TRUE(!plain.hasExpansionAudio());
}

TEST_CASE("5B savestates round-trip; FME-7 savestates keep their size") {
    const auto rom = fme7Rom();
    Fme7Mapper board(rom, 8 * 1024, true);
    board.write(0xc000, 0);
    board.write(0xe000, 5);
    board.write(0xc000, 8);
    board.write(0xe000, 12);
    for (int i = 0; i < 77; ++i) board.clockCpu();
    StateWriter saved;
    board.saveState(saved);
    Fme7Mapper other(rom, 8 * 1024, true);
    StateReader reader(saved.data());
    other.loadState(reader);
    for (int i = 0; i < 500; ++i) {
        board.clockCpu();
        other.clockCpu();
        EXPECT_TRUE(board.expansionAudio() == other.expansionAudio());
    }
    Fme7Mapper plain(rom, 8 * 1024, false);
    StateWriter plainState;
    plain.saveState(plainState);
    EXPECT_TRUE(plainState.data().size() < saved.data().size());
}

TEST_CASE("The expansion audio level is a clamped session setting, 1.0 by default") {
    EmulatorSession session;
    EXPECT_TRUE(session.expansionLevel() == audio::defaultExpansionLevel);
    session.setExpansionLevel(0.5f);
    EXPECT_TRUE(session.expansionLevel() == 0.5f);
    session.setExpansionLevel(9.0f);
    EXPECT_TRUE(session.expansionLevel() == audio::maxExpansionLevel);
    session.setExpansionLevel(-1.0f);
    EXPECT_TRUE(session.expansionLevel() == 0.0f);
}

TEST_SUIT_END
