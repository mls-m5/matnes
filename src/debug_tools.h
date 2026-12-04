#pragma once

#include "machine.h"
#include "symbols.h"
#include <deque>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace matnes {
// matnes-only debug port: CPU writes to $401B (in the unused $4018..401F test
// range, ignored by real hardware) print one byte; $0A ends the line. It only
// observes bus writes, so the write costs the same cycle and leaves open bus
// exactly as any undecoded write. Disabled unless attached (--debug-port).
class DebugPort final : public IBusObserver {
public:
    static constexpr uint16_t address = 0x401b;
    explicit DebugPort(std::ostream *out = nullptr) : _out(out) {}
    void onRead(uint16_t, uint8_t) override {}
    void onWrite(uint16_t address, uint8_t value) override;
    // Everything written so far, including an unterminated last line.
    const std::string &text() const { return _text; }
    void flush(); // Emit a pending partial line (at program end).
private:
    std::ostream *_out;
    std::string _text;
    std::string _line;
};

// Machine::observeBus takes one observer; this forwards to several.
class BusObserverFan final : public IBusObserver {
public:
    void add(IBusObserver *observer) { if (observer) _observers.push_back(observer); }
    bool empty() const { return _observers.empty(); }
    void onRead(uint16_t address, uint8_t value) override { for (auto *o : _observers) o->onRead(address, value); }
    void onWrite(uint16_t address, uint8_t value) override { for (auto *o : _observers) o->onWrite(address, value); }
private:
    std::vector<IBusObserver *> _observers;
};

struct Watchpoint {
    uint16_t address = 0;
    bool reads = true;
    bool writes = true;
};
// ADR, ADR:r, ADR:w or ADR:rw with ADR as for parseAddress().
std::optional<Watchpoint> parseWatchpoint(std::string_view text, const SymbolTable &symbols);

struct DebugRunOptions {
    uint64_t frames = 1;                 // Stop after this many published pictures.
    uint64_t maxCycles = 0;              // 0: two frames' worth of cycles per frame.
    std::optional<uint16_t> breakAt;     // Stop before executing this PC.
    std::optional<Watchpoint> watch;     // Stop after the cycle that accesses it.
    IBusObserver *extraObserver = nullptr; // E.g. a DebugPort.
};

struct DebugRunResult {
    enum class Stop { Frames, Break, Watch, Timeout } stop = Stop::Timeout;
    uint64_t cycle = 0;  // Machine CPU cycles at the stop.
    uint64_t frames = 0; // Pictures published during the run.
    // Break: the boundary state before the instruction. Watch: the access.
    std::optional<cpu::Cpu::InstructionTrace> at;
    uint16_t watchPc = 0;    // Opcode address of the instruction that accessed.
    uint16_t watchAddress = 0;
    uint8_t watchValue = 0;
    bool watchWrite = false;
    std::deque<cpu::Cpu::InstructionTrace> history; // Last 16 started instructions.
};

DebugRunResult runDebug(Machine &machine, const DebugRunOptions &options);

// Human-readable stop report: reason, registers and the recent instructions
// with symbol names, as printed by `matnes-check run`.
std::string formatDebugReport(const Machine &machine, const DebugRunResult &result, const SymbolTable &symbols);
// 16 bytes per row: "0000: 00 01 ...". Reads through side-effect-free peek.
std::string hexDump(const Machine &machine, uint16_t start, std::size_t length);
std::string hexDump(const uint8_t *bytes, std::size_t length, uint16_t base);
} // namespace matnes
