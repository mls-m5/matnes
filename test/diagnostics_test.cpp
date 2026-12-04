#include "diagnostics.h"
#include "nrom.h" // Exercise source compatibility with the shared Machine.
#include "mls-unit-test/unittest.h"

#include <sstream>
#include <vector>

namespace {
using namespace matnes::diagnostics;
constexpr bool protocolRules() {
    BlarggProtocol p;
    if (p.observe(false, 0, 0) != Action::Wait || p.seenSignature()) return false;
    if (p.observe(true, 0x80, 1) != Action::Wait || !p.seenSignature()) return false;
    if (p.observe(true, 0x81, 10) != Action::Wait) return false;
    if (p.observe(true, 0x81, 10 + blarggResetDelay - 1) != Action::Wait) return false;
    if (p.observe(true, 0x81, 10 + blarggResetDelay) != Action::Reset) return false;
    if (p.observe(true, 0x81, 20 + blarggResetDelay) != Action::Wait) return false;
    if (p.observe(true, 0x80, 21 + blarggResetDelay) != Action::Wait) return false;
    if (p.observe(true, 0, 22 + blarggResetDelay) != Action::Pass) return false;
    return p.observe(true, 1, 23 + blarggResetDelay) == Action::Fail &&
           p.observe(true, 0x82, 24 + blarggResetDelay) == Action::Fail;
}
static_assert(blarggResetDelay >= 178977);
static_assert(protocolRules());

matnes::cartrige::RomData rom(const std::vector<uint8_t> &bytes, uint16_t reset = 0xc000) {
    matnes::cartrige::RomData data;
    data.progRomData.assign(matnes::cartrige::romUnits, static_cast<char>(0xea));
    for (std::size_t i = 0; i < bytes.size(); ++i) data.progRomData.at(i) = static_cast<char>(bytes[i]);
    data.progRomData[0x3ffc] = static_cast<char>(reset & 0xffu);
    data.progRomData[0x3ffd] = static_cast<char>(reset >> 8);
    return data;
}
const std::string reference =
    "C000  A9 42  LDA #$42 A:00 X:00 Y:00 P:24 SP:FD PPU: 0,21 CYC:7\n"
    "C002  85 10  STA $10 A:42 X:00 Y:00 P:24 SP:FD PPU: 0,27 CYC:9\n"
    "C004  02     unofficial A:42 X:00 Y:00 P:24 SP:FD PPU: 0,36 CYC:12\n";
std::vector<uint8_t> protocolProgram(uint8_t status, bool signature = true) {
    std::vector<uint8_t> code;
    const auto store = [&code](uint8_t value, uint8_t low) {
        code.insert(code.end(), {0xa9, value, 0x8d, low, 0x60});
    };
    store(0x80, 0);
    if (signature) { store(0xde, 1); store(0xb0, 2); store(0x61, 3); }
    store('T', 4);
    store(status, 0);
    const auto loop = static_cast<uint16_t>(0xc000u + code.size());
    code.insert(code.end(), {0x4c, static_cast<uint8_t>(loop & 0xffu), static_cast<uint8_t>(loop >> 8)});
    return code;
}
}

TEST_SUIT_BEGIN(Diagnostics)

TEST_CASE("Nestest reference matches real bytes after explicit initialization only") {
    matnes::NromMachine machine(rom({0xa9, 0x42, 0x85, 0x10, 0x02}, 0xc100));
    EXPECT_EQ(machine.cpu().PC(), 0xc100); // Normal load must not force C000.
    std::istringstream input(reference);
    const auto result = compareNestest(machine, input, 5);
    EXPECT_TRUE(result.outcome == Outcome::Pass);
    EXPECT_EQ(result.instructions, 2u);
    EXPECT_EQ(result.cycles, 5u);
    EXPECT_EQ(machine.cpu().peek(0x10).value(), 0x42);
    EXPECT_EQ(machine.cpu().PC(), 0xc004); // Never execute the unofficial marker.
}

TEST_CASE("Each compared field reports its first mismatch and bounded history") {
    struct Mutation { const char *from; const char *to; const char *field; };
    const Mutation mutations[] = {
        {"C002", "C003", "PC"}, {"85 10", "86 10", "opcode"},
        {"A:42", "A:43", "A"}, {"X:00", "X:01", "X"},
        {"Y:00", "Y:01", "Y"}, {"P:24", "P:25", "P"},
        {"SP:FD", "SP:FC", "SP"}, {"CYC:9", "CYC:10", "CYC"},
    };
    for (const auto &mutation : mutations) {
        auto text = reference;
        const auto row = text.find('\n') + 1;
        const auto pos = text.find(mutation.from, row);
        text.replace(pos, std::string(mutation.from).size(), mutation.to);
        matnes::NromMachine machine(rom({0xa9, 0x42, 0x85, 0x10, 0x02}));
        std::istringstream input(text);
        const auto result = compareNestest(machine, input, 100);
        EXPECT_TRUE(result.outcome == Outcome::Fail);
        EXPECT_TRUE(result.message.find("reference line 2: " + std::string(mutation.field)) != std::string::npos);
        EXPECT_EQ(result.history.size(), 1u);
    }
}

TEST_CASE("Reference mode honors first registers and cycle without rebasing later rows") {
    matnes::NromMachine machine(rom({0xea, 0x02}));
    std::istringstream input(
        "C000  EA A:10 X:20 Y:30 P:65 SP:80 CYC:123\n"
        "C001  02 A:10 X:20 Y:30 P:65 SP:80 CYC:125\n");
    const auto result = compareNestest(machine, input, 2);
    EXPECT_TRUE(result.outcome == Outcome::Pass);
    EXPECT_EQ(machine.cpu().cycles(), 125u);
    EXPECT_EQ(machine.cpu().stack(), 0x80);
}

TEST_CASE("Malformed empty truncated and wrong-start references cannot pass") {
    for (const std::string &text : {std::string{}, std::string{"C000 garbage"},
            reference.substr(0, reference.find('\n') + 1),
            std::string{"C100  EA A:00 X:00 Y:00 P:24 SP:FD CYC:7\n"}}) {
        matnes::NromMachine machine(rom({0xa9, 0x42, 0x85, 0x10, 0x02}));
        std::istringstream input(text);
        EXPECT_TRUE(compareNestest(machine, input, 100).outcome == Outcome::Fail);
    }
    EXPECT_THROW(parseReferenceLine("C000  EA A:GG X:00 Y:00 P:24 SP:FD CYC:7"), std::invalid_argument);
    EXPECT_THROW(parseReferenceLine("C000  EA A:00 X:00 Y:00 P:24 SP:FD"), std::invalid_argument);
    EXPECT_EQ(parseReferenceLine("C000  EA A:00 X:00 Y:00 P:24 SP:FD CYC:7\r").cycle, 7u);
}

TEST_CASE("Reference timeout never approves an unfinished instruction") {
    matnes::NromMachine machine(rom({0xa9, 0x42, 0x85, 0x10, 0x02}));
    std::istringstream input(reference);
    const auto result = compareNestest(machine, input, 4);
    EXPECT_TRUE(result.outcome == Outcome::Timeout);
    EXPECT_EQ(result.cycles, 4u);
    EXPECT_EQ(result.instructions, 1u);
    EXPECT_EQ(machine.cpu().peek(0x10).value(), 0);
}

TEST_CASE("Reference keeps only the last sixteen instructions") {
    std::vector<uint8_t> bytes(20, 0xea);
    bytes.push_back(0x02);
    matnes::NromMachine machine(rom(bytes));
    std::ostringstream text;
    for (unsigned i = 0; i <= 20; ++i) {
        text << std::hex << (0xc000u + i) << (i == 20 ? "  02" : "  EA")
             << " A:00 X:00 Y:00 P:24 SP:FD CYC:" << std::dec << (7 + i * 2) << '\n';
    }
    std::istringstream input(text.str());
    const auto result = compareNestest(machine, input, 40);
    EXPECT_TRUE(result.outcome == Outcome::Pass);
    EXPECT_EQ(result.history.size(), 16u);
    EXPECT_EQ(result.instructions, 20u);
}

TEST_CASE("Blargg synthetic NROM publishes signature text and pass through PRG RAM") {
    matnes::NromMachine machine(rom(protocolProgram(0)));
    const auto result = runBlargg(machine, 100);
    EXPECT_TRUE(result.outcome == Outcome::Pass);
    EXPECT_EQ(result.text, std::string("T"));
    EXPECT_EQ(result.cycles, 36u);
    EXPECT_EQ(machine.cpu().peek(0x6001).value(), 0xde);
}

TEST_CASE("Blargg failures and invalid statuses are not pass") {
    for (const uint8_t status : {uint8_t{1}, uint8_t{0x7f}, uint8_t{0x82}, uint8_t{0xff}}) {
        matnes::NromMachine machine(rom(protocolProgram(status)));
        const auto result = runBlargg(machine, 100);
        EXPECT_TRUE(result.outcome == Outcome::Fail);
        EXPECT_EQ(result.text, std::string("T"));
    }
}

TEST_CASE("Blargg zero without signature and running or sticky reset time out") {
    matnes::NromMachine noSignature(rom(protocolProgram(0, false)));
    EXPECT_TRUE(runBlargg(noSignature, 100).outcome == Outcome::Timeout);
    matnes::NromMachine running(rom(protocolProgram(0x80)));
    EXPECT_TRUE(runBlargg(running, 100).outcome == Outcome::Timeout);
    auto bytes = protocolProgram(0x81);
    bytes.resize(0x103, 0xea);
    bytes[0x100] = 0x4c; bytes[0x101] = 0; bytes[0x102] = 0xc1;
    matnes::NromMachine stickyReset(rom(bytes, 0xc100));
    auto initial = *stickyReset.cpu().instructionTrace();
    initial.pc = 0xc000; // Warm reset goes to the sticky self-loop at C100.
    stickyReset.initializeTestState(initial);
    const auto result = runBlargg(stickyReset, blarggResetDelay * 2 + 100);
    EXPECT_TRUE(result.outcome == Outcome::Timeout);
    EXPECT_EQ(result.resets, 1u);
}

TEST_CASE("Blargg reset is delayed at least 100ms and preserves PRG RAM") {
    // On the second reset-vector visit, persistent $6005 selects the pass path.
    // D0 21 branches from C005 to C026. No assembler is used as an oracle.
    const std::vector<uint8_t> bytes = {
        0xad, 0x05, 0x60, 0xd0, 0x21,
        0xa9, 1, 0x8d, 5, 0x60,
        0xa9, 0x80, 0x8d, 0, 0x60,
        0xa9, 0xde, 0x8d, 1, 0x60,
        0xa9, 0xb0, 0x8d, 2, 0x60,
        0xa9, 0x61, 0x8d, 3, 0x60,
        0xa9, 0x81, 0x8d, 0, 0x60,
        0x4c, 0x23, 0xc0,
        0xa9, 0, 0x8d, 0, 0x60,
    };
    matnes::NromMachine machine(rom(bytes));
    const auto result = runBlargg(machine, blarggResetDelay + 100);
    EXPECT_TRUE(result.outcome == Outcome::Pass);
    EXPECT_EQ(result.resets, 1u);
    EXPECT_TRUE(result.cycles >= blarggResetDelay);
    EXPECT_EQ(machine.cpu().peek(0x6005).value(), 1);
    EXPECT_EQ(machine.cpu().stack(), 0xfa);
}

TEST_CASE("Diagnostic text is bounded even when the ROM omits its terminator") {
    auto bytes = protocolProgram(0x80);
    bytes.resize(bytes.size() - 3); // Remove its final self-loop.
    bytes.insert(bytes.end(), {0xa9, 0x41});
    for (unsigned page = 0; page < 16; ++page) {
        bytes.insert(bytes.end(), {0xa2, 0, 0x9d, 4, static_cast<uint8_t>(0x60u + page), 0xe8, 0xd0, 0xfa});
    }
    bytes.insert(bytes.end(), {0xa9, 0, 0x8d, 0, 0x60});
    matnes::NromMachine machine(rom(bytes));
    const auto result = runBlargg(machine, 50000);
    EXPECT_TRUE(result.outcome == Outcome::Pass);
    EXPECT_TRUE(result.text.size() < 4200);
    EXPECT_TRUE(result.text.find("truncated at 4096") != std::string::npos);
}

TEST_CASE("CPU failure remains failure with recent instruction context") {
    matnes::NromMachine machine(rom({0x02}));
    const auto result = runBlargg(machine, 10);
    EXPECT_TRUE(result.outcome == Outcome::Fail);
    EXPECT_TRUE(result.message.find("invalid opcode 2") != std::string::npos);
    EXPECT_EQ(result.history.size(), 1u);
}

TEST_CASE("NROM diagnostic PRG RAM covers both endpoints and survives warm reset") {
    matnes::NromMachine machine(rom({0xa9, 0x42, 0x8d, 0, 0x60, 0x8d, 0xff, 0x7f}));
    for (int i = 0; i < 10; ++i) machine.tick();
    EXPECT_EQ(machine.cpu().peek(0x6000).value(), 0x42);
    EXPECT_EQ(machine.cpu().peek(0x7fff).value(), 0x42);
    machine.requestReset();
    for (int i = 0; i < 7; ++i) machine.tick();
    EXPECT_EQ(machine.cpu().peek(0x6000).value(), 0x42);
    EXPECT_EQ(machine.cpu().peek(0x7fff).value(), 0x42);
}

TEST_SUIT_END
