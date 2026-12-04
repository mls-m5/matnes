#include "assembler_rom.h"
#include "debug_tools.h"
#include "mls-unit-test/unittest.h"

#include <sstream>

namespace {
using namespace matnes;

AssemblyImage debugImage() { return assembleFile(MATNES_TROM_DEBUG); }

uint16_t label(const AssemblyImage &image, const char *name) { return image.labels.at(name); }
} // namespace

TEST_SUIT_BEGIN(DebugTools)

TEST_CASE("Debug port prints HEJ $2A from the CC0 debug program") {
    const auto image = debugImage();
    Machine machine(buildNromAssembly(image));
    std::ostringstream err;
    DebugPort port(&err);
    DebugRunOptions options;
    options.frames = 1;
    options.extraObserver = &port;
    const auto result = runDebug(machine, options);
    EXPECT_TRUE(result.stop == DebugRunResult::Stop::Frames);
    EXPECT_EQ(port.text(), std::string("HEJ $2A\n"));
    EXPECT_EQ(err.str(), std::string("HEJ $2A\n"));
    EXPECT_EQ(machine.peek(0x10).value(), 0x2a);
}

TEST_CASE("Debug port observation changes no timing, state or open bus") {
    const auto image = debugImage();
    Machine plain(buildNromAssembly(image));
    Machine observed(buildNromAssembly(image));
    DebugPort port;
    observed.observeBus(&port);
    for (int i = 0; i < 400; ++i) {
        plain.tickCpuCycle();
        observed.tickCpuCycle();
        EXPECT_EQ(plain.openBus(), observed.openBus());
        EXPECT_EQ(plain.cpu().PC(), observed.cpu().PC());
    }
    EXPECT_EQ(port.text(), std::string("HEJ $2A\n"));
    EXPECT_TRUE(plain.cpu().instructionTrace() == observed.cpu().instructionTrace());
}

TEST_CASE("Breakpoint on a label stops before the instruction on the right cycle") {
    const auto image = debugImage();
    const auto store = label(image, "STORE");
    // Independent reference: step until the first boundary at STORE.
    Machine reference(buildNromAssembly(image));
    uint64_t expectedCycle = 0;
    for (int i = 0; i < 5000 && expectedCycle == 0; ++i) {
        if (const auto trace = reference.instructionTrace(); trace && trace->pc == store) expectedCycle = trace->cycle;
        else reference.tickCpuCycle();
    }
    EXPECT_NE(expectedCycle, 0u);

    Machine machine(buildNromAssembly(image));
    DebugRunOptions options;
    options.frames = 2;
    options.breakAt = store;
    const auto result = runDebug(machine, options);
    EXPECT_TRUE(result.stop == DebugRunResult::Stop::Break);
    EXPECT_EQ(result.at->pc, store);
    EXPECT_EQ(result.at->cycle, expectedCycle);
    EXPECT_EQ(result.cycle, expectedCycle);
    EXPECT_EQ(machine.peek(0x10).value(), 0); // STA not executed yet.
    EXPECT_EQ(result.history.size(), 16u);
    EXPECT_EQ(result.history.back().pc, static_cast<uint16_t>(store - 2)); // LDA #$2A before it.
}

TEST_CASE("Write watch on $0010 reports the storing instruction's PC") {
    const auto image = debugImage();
    SymbolTable symbols;
    std::istringstream text(formatSymbols(image));
    symbols = SymbolTable::parse(text);
    Machine machine(buildNromAssembly(image));
    DebugRunOptions options;
    options.frames = 2;
    options.watch = parseWatchpoint("$0010:w", symbols);
    const auto result = runDebug(machine, options);
    EXPECT_TRUE(result.stop == DebugRunResult::Stop::Watch);
    EXPECT_EQ(result.watchPc, label(image, "STORE"));
    EXPECT_EQ(result.watchAddress, 0x10);
    EXPECT_EQ(result.watchValue, 0x2a);
    EXPECT_TRUE(result.watchWrite);
    const auto report = formatDebugReport(machine, result, symbols);
    EXPECT_TRUE(report.find("watch write $0010 = $2A by PC $C016 (STORE)") != std::string::npos);

    Machine readOnly(buildNromAssembly(image));
    options.watch = parseWatchpoint("$10:r", symbols);
    options.frames = 1;
    EXPECT_TRUE(runDebug(readOnly, options).stop == DebugRunResult::Stop::Frames); // Never read.
}

TEST_CASE("Symbol files list labels then constants and parse back") {
    std::istringstream source("FAR = $1234 * 16\nNEG = -1\nVALUE = $42\n.org $C000\nstart: NOP\n@loop: JMP @loop\n");
    const auto image = assembleProgram(source);
    const auto text = formatSymbols(image);
    EXPECT_EQ(text, std::string("C000 START\nC001 START@LOOP\n0042 VALUE\n"));
    std::istringstream input(text + "; comment\n\nbeef BEEF\n");
    const auto symbols = SymbolTable::parse(input);
    EXPECT_EQ(symbols.find("start@loop").value(), 0xc001);
    EXPECT_EQ(symbols.nameAt(0xc000).value(), std::string("START"));
    EXPECT_EQ(parseAddress("$C001", symbols).value(), 0xc001);
    EXPECT_EQ(parseAddress("0x0042", symbols).value(), 0x42);
    EXPECT_EQ(parseAddress("value", symbols).value(), 0x42);
    EXPECT_EQ(parseAddress("BEEF", symbols).value(), 0xbeef);
    EXPECT_TRUE(!parseAddress("missing", symbols));
    EXPECT_TRUE(!parseWatchpoint("$10:x", symbols));
    const auto both = parseWatchpoint("start", symbols);
    EXPECT_TRUE(both && both->reads && both->writes && both->address == 0xc000);
    std::istringstream bad("C000\n");
    EXPECT_THROW(SymbolTable::parse(bad), std::invalid_argument);
    std::istringstream range("10000 BIG\n");
    EXPECT_THROW(SymbolTable::parse(range), std::invalid_argument);
}

TEST_SUIT_END
