#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace matnes {
// Malformed, truncated or incompatible savestate data.
class StateError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Little-endian binary writer for savestates. A section is a 4-character tag
// followed by a 32-bit length and its payload, so readers can check sizes.
class StateWriter {
public:
    void u8(uint8_t value) { _data.push_back(static_cast<char>(value)); }
    void u16(uint16_t value) { u8(static_cast<uint8_t>(value)); u8(static_cast<uint8_t>(value >> 8)); }
    void u32(uint32_t value) { u16(static_cast<uint16_t>(value)); u16(static_cast<uint16_t>(value >> 16)); }
    void u64(uint64_t value) { u32(static_cast<uint32_t>(value)); u32(static_cast<uint32_t>(value >> 32)); }
    void i32(int32_t value) { u32(static_cast<uint32_t>(value)); }
    void boolean(bool value) { u8(value ? 1 : 0); }
    void bytes(const uint8_t *data, std::size_t size) { _data.append(reinterpret_cast<const char *>(data), size); }
    template <std::size_t N> void bytes(const std::array<uint8_t, N> &data) { bytes(data.data(), N); }
    void raw(std::string_view data) { _data.append(data); }

    // Starts a section; finish it with endSection() (sections do not nest).
    void beginSection(std::string_view tag) {
        if (tag.size() != 4) throw std::logic_error("state section tags have four characters");
        _data.append(tag);
        _sectionStart = _data.size();
        u32(0);
    }
    void endSection() {
        const auto length = static_cast<uint32_t>(_data.size() - _sectionStart - 4);
        for (unsigned i = 0; i < 4; ++i) _data[_sectionStart + i] = static_cast<char>((length >> (8 * i)) & 0xffu);
    }
    const std::string &data() const { return _data; }

private:
    std::string _data;
    std::size_t _sectionStart = 0;
};

class StateReader {
public:
    explicit StateReader(std::string_view data, uint16_t version = 0) : _data(data), _version(version) {}
    // The file's format version, for reading older layouts (0: current).
    // Sections inherit it from the reader they come from.
    uint16_t version() const { return _version; }
    void setVersion(uint16_t version) { _version = version; }
    // True when the data has the fields added in format `version`.
    bool atLeast(uint16_t version) const { return _version == 0 || _version >= version; }
    uint8_t u8() {
        need(1);
        return static_cast<uint8_t>(_data[_pos++]);
    }
    uint16_t u16() { const uint16_t low = u8(); return static_cast<uint16_t>(low | (u8() << 8)); }
    uint32_t u32() { const uint32_t low = u16(); return low | (static_cast<uint32_t>(u16()) << 16); }
    uint64_t u64() { const uint64_t low = u32(); return low | (static_cast<uint64_t>(u32()) << 32); }
    int32_t i32() { return static_cast<int32_t>(u32()); }
    bool boolean() {
        const auto value = u8();
        if (value > 1) throw StateError("savestate holds an invalid boolean");
        return value != 0;
    }
    void bytes(uint8_t *data, std::size_t size) {
        need(size);
        for (std::size_t i = 0; i < size; ++i) data[i] = static_cast<uint8_t>(_data[_pos + i]);
        _pos += size;
    }
    template <std::size_t N> void bytes(std::array<uint8_t, N> &data) { bytes(data.data(), N); }
    std::string_view raw(std::size_t size) {
        need(size);
        const auto view = _data.substr(_pos, size);
        _pos += size;
        return view;
    }
    // Reads the next section, which must carry `tag`, as its own reader.
    StateReader section(std::string_view tag) {
        const auto found = raw(4);
        if (found != tag) {
            throw StateError("savestate section '" + std::string(tag) + "' expected, found '" + std::string(found) + "'");
        }
        const auto length = u32();
        return StateReader(raw(length), _version);
    }
    std::size_t remaining() const { return _data.size() - _pos; }
    // Every byte of a section must be consumed: catches layout mismatches.
    void finish() const {
        if (_pos != _data.size()) throw StateError("savestate section has unexpected trailing data");
    }
    // A value read from a file that must lie in [0, limit].
    template <typename T> static T bounded(T value, T limit, const char *what) {
        if (value > limit) throw StateError(std::string("savestate value out of range: ") + what);
        return value;
    }

private:
    void need(std::size_t size) const {
        if (size > _data.size() - _pos) throw StateError("savestate data ends early");
    }
    std::string_view _data;
    std::size_t _pos = 0;
    uint16_t _version = 0;
};
} // namespace matnes
