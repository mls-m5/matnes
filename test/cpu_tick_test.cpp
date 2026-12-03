#include "cpu.h"
#include "mls-unit-test/unittest.h"

TEST_SUIT_BEGIN(CpuTick)

TEST_CASE("LDA immediate and STA zero page store $42 in RAM[$0010]") {
    matnes::cpu::Cpu cpu;
    cpu.store(0x0000, 0xa9); // LDA #$42
    cpu.store(0x0001, 0x42);
    cpu.store(0x0002, 0x85); // STA $10
    cpu.store(0x0003, 0x10);

    // LDA immediate takes two cycles. STA zero page takes three.
    for (int tick = 0; tick < 5; ++tick) {
        cpu.tick();
    }

    EXPECT_EQ(static_cast<unsigned>(cpu.ramBig(0x0010)), 0x42u);
}

TEST_SUIT_END
