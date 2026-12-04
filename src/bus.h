#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include "state_io.h"

namespace matnes {

class IBusComponent {
public:
    virtual ~IBusComponent() = default;

    // Try to write to component, return true if successfull
    virtual bool write(uint16_t address, uint8_t value) = 0;

    // Try to read a byte return empty if not in range
    virtual std::optional<uint8_t> read(uint16_t address) = 0;

    // Debugger read. Never fall back to read(), which may change hardware state.
    virtual std::optional<uint8_t> peek(uint16_t) const { return std::nullopt; }

    // Variants for devices that drive only some data lines; the undriven ones
    // keep the bus's last driven value (open bus). Default: drive all or none.
    virtual std::optional<uint8_t> readWithOpenBus(uint16_t address, uint8_t) { return read(address); }
    virtual std::optional<uint8_t> peekWithOpenBus(uint16_t address, uint8_t) const { return peek(address); }

    // PI3 fast path for plain ROM at $8000-$FFFF: the 8 KiB block a read of
    // `address` returns bytes from, with no side effects, or nullptr for the
    // normal read(). Valid while *readWindowGeneration() is unchanged;
    // components without windows return nullptr from both.
    virtual const uint8_t *readWindow(uint16_t) const { return nullptr; }
    virtual const uint32_t *readWindowGeneration() const { return nullptr; }
};

// Optional instrumentation for physical CPU bus transactions. Debugger peek
// is deliberately invisible. The observer must outlive its attachment.
class IBusObserver {
public:
    virtual ~IBusObserver() = default;
    virtual void onRead(uint16_t address, uint8_t value) = 0;
    virtual void onWrite(uint16_t address, uint8_t value) = 0;
};

//! A bus from the cpu to memory etc.
//! The 2k register is built in to make the raw buss constexpr
//! for testing
// One CPU bus cycle as seen by a probe (see Bus::beginProbe).
struct BusAccess {
    uint16_t address = 0;
    bool write = false;
};

class Bus {
public:
    constexpr Bus() = default;
    constexpr Bus(const Bus &) = default;
    constexpr Bus &operator=(const Bus &) = default;

    constexpr void observe(IBusObserver *observer) { _observer = observer; }

    constexpr bool connect(IBusComponent &component) {
        if (_nConnections == _components.size()) {
            return false;
        }
        _components[_nConnections++] = &component;
        _windowGenerationSource = _nConnections == 1 ? component.readWindowGeneration() : nullptr;
        if (_windowGenerationSource) _windowGeneration = *_windowGenerationSource - 1u; // Fill on first use.
        return true;
    }

    // Probe mode, used on a throwaway copy of the CPU: accesses are recorded
    // (the first one is kept), reads answer side-effect free, writes vanish.
    constexpr void beginProbe() {
        _probe = true;
        _probed.reset();
    }
    constexpr std::optional<BusAccess> probedAccess() const { return _probed; }

    constexpr void write(uint16_t address, uint8_t value) {
        if (_probe) {
            if (!_probed) _probed = BusAccess{address, true};
            return;
        }
        if (_observer) _observer->onWrite(address, value);
        _openBus = value;
        if (address < _ram.size() * 4) {
            // Ram is mirrored 4 times
            _ram.at(address % _ram.size()) = value;
        }
        else {
            for (size_t i = 0; i < _nConnections; ++i) {
                if (_components[i]->write(address, value)) {
                    return;
                }
            }
        }
    }

    // A read that nothing answers returns the last driven value (open bus).
    // Every completed read or write drives the bus.
    constexpr uint8_t read(uint16_t address) {
        if (_probe) {
            if (!_probed) _probed = BusAccess{address, false};
            return peek(address).value_or(_openBus);
        }
        uint8_t value = _openBus;
        if (address < _ram.size() * 4) {
            value = _ram.at(address % _ram.size());
        } else if (const uint8_t *window = address >= 0x8000 ? romWindow(address) : nullptr) {
            value = window[address & 0x1fffu];
        } else {
            for (size_t i = 0; i < _nConnections; ++i) {
                if (auto data = _components[i]->readWithOpenBus(address, _openBus)) {
                    value = *data;
                    break;
                }
            }
        }
        _openBus = value;
        if (_observer) _observer->onRead(address, value);
        return value;
    }

    // Debugger write to internal RAM only (RAM search value locks). Not a bus
    // cycle: no observer, no open-bus change, no device sees it.
    constexpr bool pokeRam(uint16_t address, uint8_t value) {
        if (address >= _ram.size() * 4) return false;
        _ram.at(address % _ram.size()) = value;
        return true;
    }

    // Frontend memory access (libretro cheats/achievements): the 2 KiB of
    // internal RAM itself. Writes are not bus cycles, as with pokeRam.
    std::span<uint8_t> ramBytes() { return _ram; }

    constexpr std::optional<uint8_t> peek(uint16_t address) const {
        if (address < _ram.size() * 4) {
            return _ram.at(address % _ram.size());
        }
        for (std::size_t i = 0; i < _nConnections; ++i) {
            if (auto data = _components[i]->peekWithOpenBus(address, _openBus)) {
                return data;
            }
        }
        return std::nullopt;
    }

    constexpr uint8_t openBus() const { return _openBus; }
    // Savestates: internal RAM and the open-bus latch. Wiring (components,
    // observer) belongs to the machine, not to the state.
    void saveState(StateWriter &out) const {
        out.u8(_openBus);
        out.bytes(_ram);
    }
    void loadState(StateReader &in) {
        const uint8_t openBus = in.u8();
        std::array<uint8_t, 1024 * 2> ram{};
        in.bytes(ram);
        _openBus = openBus;
        _ram = ram;
    }

private:
    // ROM windows exist only while the cartridge map is the bus's single
    // device (as in Machine), so no other component could answer first.
    constexpr const uint8_t *romWindow(uint16_t address) {
        if (!_windowGenerationSource) return nullptr;
        if (*_windowGenerationSource != _windowGeneration) {
            _windowGeneration = *_windowGenerationSource;
            for (unsigned i = 0; i < 4; ++i) {
                _windows[i] = _components[0]->readWindow(static_cast<uint16_t>(0x8000u + i * 0x2000u));
            }
        }
        return _windows[(address >> 13) & 3u];
    }

    const uint32_t *_windowGenerationSource = nullptr;
    uint32_t _windowGeneration = 0;
    std::array<const uint8_t *, 4> _windows = {};

    IBusObserver *_observer = nullptr;
    uint8_t _openBus = 0;
    std::array<uint8_t, 1024 * 2> _ram = {};
    std::array<IBusComponent *, 16> _components = {};
    size_t _nConnections = 0;
    bool _probe = false;
    std::optional<BusAccess> _probed;
};

} // namespace matnes
