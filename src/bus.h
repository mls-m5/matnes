#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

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
        return true;
    }

    constexpr void write(uint16_t address, uint8_t value) {
        if (_observer) _observer->onWrite(address, value);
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

    constexpr uint8_t read(uint16_t address) const {
        uint8_t value = 0;
        if (address < _ram.size() * 4) {
            value = _ram.at(address % _ram.size());
        } else {
            for (size_t i = 0; i < _nConnections; ++i) {
                if (auto data = _components[i]->read(address)) {
                    value = *data;
                    break;
                }
            }
        }
        if (_observer) _observer->onRead(address, value);
        return value;
    }

    constexpr std::optional<uint8_t> peek(uint16_t address) const {
        if (address < _ram.size() * 4) {
            return _ram.at(address % _ram.size());
        }
        for (std::size_t i = 0; i < _nConnections; ++i) {
            if (auto data = _components[i]->peek(address)) {
                return data;
            }
        }
        return std::nullopt;
    }

private:
    IBusObserver *_observer = nullptr;
    std::array<uint8_t, 1024 * 2> _ram = {};
    std::array<IBusComponent *, 16> _components = {};
    size_t _nConnections = 0;
};

} // namespace matnes
