#include "recording.h"

#include "machine.h"
#include "savestate.h"

#include <charconv>
#include <iomanip>
#include <istream>
#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string hex(uint64_t value, int width) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0') << std::setw(width) << value;
    return out.str();
}

template <typename T> T number(std::string_view text, int base, const std::string &what) {
    T value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (text.empty() || result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        throw std::invalid_argument("bad " + what + " '" + std::string(text) + "'");
    }
    return value;
}
} // namespace

std::array<uint8_t, 2> Recording::padsAt(uint64_t frame) const {
    std::array<uint8_t, 2> pads{};
    for (const auto &change : changes) {
        if (change.frame > frame) break;
        pads = change.pads;
    }
    return pads;
}

void InputRecorder::frame(uint64_t index, std::array<uint8_t, 2> pads) {
    // Pads start released, so only real changes are written.
    const std::array<uint8_t, 2> previous = _changes.empty() ? std::array<uint8_t, 2>{} : _changes.back().pads;
    if (pads != previous) _changes.push_back({index, pads});
}

std::string formatRecording(const Recording &recording) {
    std::ostringstream out;
    out << "MATNES-RECORDING 1\n";
    out << "rom-crc " << hex(recording.romCrc, 8) << '\n';
    out << "region " << regionName(recording.region) << '\n';
    out << "emulator " << recording.emulator << '\n';
    if (recording.startState) out << "start state " << base64Encode(*recording.startState) << '\n';
    else out << "start cold\n";
    out << "frames " << recording.frames << '\n';
    out << "# frame pad1 pad2\n";
    for (const auto &change : recording.changes) {
        out << change.frame << ' ' << hex(change.pads[0], 2) << ' ' << hex(change.pads[1], 2) << '\n';
    }
    return out.str();
}

Recording parseRecording(std::istream &input) {
    Recording recording;
    std::size_t lineNumber = 0;
    const auto fail = [&](const std::string &message) -> std::invalid_argument {
        return std::invalid_argument("recording line " + std::to_string(lineNumber) + ": " + message);
    };
    std::string line;
    const auto next = [&]() -> bool {
        while (std::getline(input, line)) {
            ++lineNumber;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line.front() == '#') continue;
            return true;
        }
        return false;
    };
    const auto field = [&](std::string_view key) -> std::string {
        if (!next()) throw fail("missing '" + std::string(key) + "'");
        if (line.rfind(std::string(key) + " ", 0) != 0) throw fail("expected '" + std::string(key) + " ...'");
        return line.substr(key.size() + 1);
    };
    if (!next() || line != "MATNES-RECORDING 1") throw fail("not a matnes recording (expected 'MATNES-RECORDING 1')");
    try {
        recording.romCrc = number<uint32_t>(field("rom-crc"), 16, "ROM CRC");
        const auto region = parseRegion(field("region"));
        if (!region) throw fail("region must be ntsc or pal");
        recording.region = *region;
        recording.emulator = field("emulator");
        const auto start = field("start");
        if (start == "cold") {
            recording.startState.reset();
        } else if (start.rfind("state ", 0) == 0) {
            recording.startState = base64Decode(start.substr(6));
        } else {
            throw fail("start must be 'cold' or 'state <base64>'");
        }
        recording.frames = number<uint64_t>(field("frames"), 10, "frame count");
        while (next()) {
            std::istringstream fields(line);
            std::string frame, pad1, pad2, extra;
            if (!(fields >> frame >> pad1 >> pad2) || (fields >> extra)) throw fail("expected 'frame pad1 pad2'");
            InputChange change{number<uint64_t>(frame, 10, "frame"),
                               {number<uint8_t>(pad1, 16, "pad mask"), number<uint8_t>(pad2, 16, "pad mask")}};
            if (!recording.changes.empty() && change.frame <= recording.changes.back().frame) {
                throw fail("frames must increase");
            }
            if (change.frame >= recording.frames) throw fail("change after the recorded length");
            recording.changes.push_back(change);
        }
    } catch (const std::invalid_argument &error) {
        const std::string message = error.what();
        if (message.rfind("recording line", 0) == 0) throw;
        throw fail(message);
    }
    return recording;
}

void prepareMachineForRecording(Machine &machine, const Recording &recording) {
    const auto crc = prgChrCrc32(machine.cartridge().rom());
    if (crc != recording.romCrc) {
        throw std::invalid_argument("recording is for ROM " + hex(recording.romCrc, 8) + ", loaded ROM is " + hex(crc, 8));
    }
    if (machine.timing().region != recording.region) {
        throw std::invalid_argument(std::string("recording was made on ") + regionName(recording.region) +
                                    ", the machine runs " + regionName(machine.timing().region));
    }
    if (recording.startState) loadMachineState(machine, *recording.startState);
}

std::string base64Encode(const std::string &bytes) {
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        uint32_t chunk = static_cast<uint8_t>(bytes[i]) << 16;
        if (i + 1 < bytes.size()) chunk |= static_cast<uint8_t>(bytes[i + 1]) << 8;
        if (i + 2 < bytes.size()) chunk |= static_cast<uint8_t>(bytes[i + 2]);
        out.push_back(alphabet[(chunk >> 18) & 63]);
        out.push_back(alphabet[(chunk >> 12) & 63]);
        out.push_back(i + 1 < bytes.size() ? alphabet[(chunk >> 6) & 63] : '=');
        out.push_back(i + 2 < bytes.size() ? alphabet[chunk & 63] : '=');
    }
    return out;
}

std::string base64Decode(const std::string &text) {
    if (text.size() % 4 != 0) throw std::invalid_argument("base64 length is not a multiple of 4");
    std::string out;
    out.reserve(text.size() / 4 * 3);
    for (std::size_t i = 0; i < text.size(); i += 4) {
        uint32_t chunk = 0;
        int padding = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            const char c = text[i + j];
            chunk <<= 6;
            if (c == '=' && i + 4 == text.size() && j >= 2) {
                ++padding;
                continue;
            }
            if (padding != 0) throw std::invalid_argument("bad base64 padding");
            const auto position = alphabet.find(c);
            if (position == std::string_view::npos) throw std::invalid_argument("bad base64 character");
            chunk |= static_cast<uint32_t>(position);
        }
        out.push_back(static_cast<char>((chunk >> 16) & 0xff));
        if (padding < 2) out.push_back(static_cast<char>((chunk >> 8) & 0xff));
        if (padding < 1) out.push_back(static_cast<char>(chunk & 0xff));
    }
    return out;
}
} // namespace matnes
