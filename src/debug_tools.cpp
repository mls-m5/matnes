#include "debug_tools.h"

#include <iomanip>
#include <ostream>
#include <sstream>

namespace matnes {
namespace {
std::string hex(unsigned value, int width) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0') << std::setw(width) << value;
    return out.str();
}
std::string named(uint16_t address, const SymbolTable &symbols) {
    const auto name = symbols.nameAt(address);
    return name ? " (" + *name + ")" : std::string{};
}

class WatchObserver final : public IBusObserver {
public:
    explicit WatchObserver(const std::optional<Watchpoint> &watch) : _watch(watch) {}
    void onRead(uint16_t address, uint8_t value) override { record(address, value, false); }
    void onWrite(uint16_t address, uint8_t value) override { record(address, value, true); }
    bool hit = false;
    uint16_t address = 0;
    uint8_t value = 0;
    bool write = false;
private:
    void record(uint16_t at, uint8_t data, bool isWrite) {
        if (hit || !_watch || at != _watch->address) return;
        if (isWrite ? !_watch->writes : !_watch->reads) return;
        hit = true;
        address = at;
        value = data;
        write = isWrite;
    }
    std::optional<Watchpoint> _watch;
};
} // namespace

void DebugPort::onWrite(uint16_t at, uint8_t value) {
    if (at != address) return;
    const char c = static_cast<char>(value);
    _text.push_back(c);
    if (value == 0x0a) {
        if (_out) *_out << _line << '\n' << std::flush;
        _line.clear();
    } else {
        _line.push_back(c);
    }
}

void DebugPort::flush() {
    if (_out && !_line.empty()) *_out << _line << '\n' << std::flush;
    _line.clear();
}

std::optional<Watchpoint> parseWatchpoint(std::string_view text, const SymbolTable &symbols) {
    Watchpoint watch;
    const auto colon = text.rfind(':');
    if (colon != std::string_view::npos) {
        const auto mode = text.substr(colon + 1);
        if (mode == "r") watch.writes = false;
        else if (mode == "w") watch.reads = false;
        else if (mode != "rw") return std::nullopt;
        text = text.substr(0, colon);
    }
    const auto address = parseAddress(text, symbols);
    if (!address) return std::nullopt;
    watch.address = *address;
    return watch;
}

DebugRunResult runDebug(Machine &machine, const DebugRunOptions &options) {
    DebugRunResult result;
    WatchObserver watcher(options.watch);
    BusObserverFan fan;
    fan.add(&watcher);
    fan.add(options.extraObserver);
    machine.observeBus(&fan);
    // Same budget convention as `matnes-check frames`: two frames per picture.
    constexpr uint64_t budgetPerFrame = 2 * 33248;
    const uint64_t budget = options.maxCycles != 0 ? options.maxCycles : options.frames * budgetPerFrame;
    const uint64_t startCycle = machine.clocks().cpuCycles;
    const uint64_t startFrame = machine.ppuClock().frameNumber();
    uint16_t currentPc = machine.cpu().PC();
    const auto finish = [&](DebugRunResult::Stop stop) {
        result.stop = stop;
        result.cycle = machine.clocks().cpuCycles;
        result.frames = machine.ppuClock().frameNumber() - startFrame;
        machine.observeBus(nullptr);
        return result;
    };
    while (machine.clocks().cpuCycles - startCycle < budget) {
        if (const auto trace = machine.instructionTrace()) {
            if (options.breakAt && trace->pc == *options.breakAt) {
                result.at = *trace;
                return finish(DebugRunResult::Stop::Break);
            }
            result.history.push_back(*trace);
            if (result.history.size() > 16) result.history.pop_front();
            currentPc = trace->pc;
        }
        machine.tickCpuCycle();
        if (watcher.hit) {
            result.watchPc = currentPc;
            result.watchAddress = watcher.address;
            result.watchValue = watcher.value;
            result.watchWrite = watcher.write;
            return finish(DebugRunResult::Stop::Watch);
        }
        if (machine.ppuClock().frameNumber() - startFrame >= options.frames) return finish(DebugRunResult::Stop::Frames);
    }
    return finish(DebugRunResult::Stop::Timeout);
}

std::string formatDebugReport(const Machine &machine, const DebugRunResult &result, const SymbolTable &symbols) {
    std::ostringstream out;
    switch (result.stop) {
    case DebugRunResult::Stop::Frames:
        out << "STOP: " << result.frames << " frames";
        break;
    case DebugRunResult::Stop::Break:
        out << "STOP: break at $" << hex(result.at->pc, 4) << named(result.at->pc, symbols);
        break;
    case DebugRunResult::Stop::Watch:
        out << "STOP: watch " << (result.watchWrite ? "write" : "read") << " $" << hex(result.watchAddress, 4)
            << named(result.watchAddress, symbols) << " = $" << hex(result.watchValue, 2) << " by PC $"
            << hex(result.watchPc, 4) << named(result.watchPc, symbols);
        break;
    case DebugRunResult::Stop::Timeout:
        out << "TIMEOUT: cycle budget spent after " << result.frames << " frames";
        break;
    }
    out << " cycle=" << result.cycle << '\n';
    const auto &cpu = machine.cpu();
    out << "CPU: PC:$" << hex(cpu.PC(), 4) << named(cpu.PC(), symbols) << " A:" << hex(cpu.A(), 2)
        << " X:" << hex(cpu.X(), 2) << " Y:" << hex(cpu.Y(), 2) << " P:" << hex(cpu.status(), 2)
        << " SP:" << hex(cpu.stack(), 2) << '\n';
    out << "Recent instructions (up to 16):\n";
    for (const auto &trace : result.history) {
        out << "  CYC:" << trace.cycle << " PC:$" << hex(trace.pc, 4) << ':'
            << (trace.opcode ? hex(*trace.opcode, 2) : std::string("??")) << " A:" << hex(trace.a, 2)
            << " X:" << hex(trace.x, 2) << " Y:" << hex(trace.y, 2) << " P:" << hex(trace.p, 2)
            << " SP:" << hex(trace.sp, 2) << named(trace.pc, symbols) << '\n';
    }
    return out.str();
}

std::string hexDump(const uint8_t *bytes, std::size_t length, uint16_t base) {
    std::ostringstream out;
    for (std::size_t row = 0; row < length; row += 16) {
        out << hex(static_cast<unsigned>(base + row) & 0xffffu, 4) << ':';
        for (std::size_t i = row; i < row + 16 && i < length; ++i) out << ' ' << hex(bytes[i], 2);
        out << '\n';
    }
    return out.str();
}

std::string hexDump(const Machine &machine, uint16_t start, std::size_t length) {
    std::vector<uint8_t> bytes(length);
    for (std::size_t i = 0; i < length; ++i) {
        bytes[i] = machine.peek(static_cast<uint16_t>(start + i)).value_or(0);
    }
    return hexDump(bytes.data(), bytes.size(), start);
}
} // namespace matnes
