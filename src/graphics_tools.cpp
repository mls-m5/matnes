#include "graphics_tools.h"

#include "level_map.h"
#include "machine.h"
#include "nes_ppu.h"
#include "recording.h"
#include "rom_file.h"
#include "sprite_dump.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace matnes::graphics {
namespace {
struct Options {
    std::string rom, play, out;
    uint64_t frames = 0; // 0: the whole recording.
    std::optional<bool> spriteLimit;
    std::map<std::string, std::string> extra;
};

Options parse(const std::vector<std::string> &args, const std::string &command,
              const std::vector<std::string> &extraNames = {}) {
    Options o;
    for (std::size_t i = 0; i < args.size(); i += 2) {
        if (i + 1 >= args.size()) throw std::invalid_argument("missing value for " + args[i]);
        const std::string &name = args[i], &value = args[i + 1];
        if (name == "--rom") {
            o.rom = value;
        } else if (name == "--play") {
            o.play = value;
        } else if (name == "--out") {
            o.out = value;
        } else if (name == "--frames") {
            const auto result = std::from_chars(value.data(), value.data() + value.size(), o.frames);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || o.frames == 0) {
                throw std::invalid_argument("--frames expects a positive decimal integer");
            }
        } else if (name == "--sprite-limit") {
            if (value != "on" && value != "off") throw std::invalid_argument("--sprite-limit must be on or off");
            o.spriteLimit = value == "on";
        } else if (std::find(extraNames.begin(), extraNames.end(), name) != extraNames.end()) {
            o.extra[name] = value;
        } else {
            throw std::invalid_argument(command + ": unknown option " + name);
        }
    }
    if (o.rom.empty() || o.play.empty() || o.out.empty()) {
        throw std::invalid_argument(command + " needs --rom, --play and --out");
    }
    return o;
}

// Plays the recording (or its first `frames` pictures) with `observer` on the PPU.
uint64_t play(const Options &o, PpuObserver &observer) {
    std::ifstream file(o.play, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open recording " + o.play);
    const Recording recording = parseRecording(file);
    std::istringstream romBytes(romfile::read(o.rom));
    Machine machine(cartrige::loadRom(romBytes), recording.region);
    prepareMachineForRecording(machine, recording);
    auto *ppu = dynamic_cast<NesPpu *>(const_cast<IPpu *>(&machine.ppuClock()));
    if (!ppu) throw std::logic_error("graphics analysis requires the NES PPU");
    if (o.spriteLimit) ppu->setSpriteLimit(*o.spriteLimit);
    ppu->setObserver(&observer);
    const uint64_t frames = o.frames ? std::min(o.frames, recording.frames) : recording.frames;
    for (uint64_t frame = 0; frame < frames; ++frame) {
        const auto pads = recording.padsAt(frame);
        machine.setButtons(0, pads[0]);
        machine.setButtons(1, pads[1]);
        if (!machine.runUntilFrame(2 * 33248)) {
            ppu->setObserver(nullptr);
            throw std::runtime_error("no picture within the cycle budget at frame " + std::to_string(frame));
        }
    }
    ppu->setObserver(nullptr);
    return frames;
}
} // namespace

int runSpritesCommand(const std::vector<std::string> &args, std::ostream &, std::ostream &err) {
    const Options o = parse(args, "sprites");
    SpriteDumper dumper{std::filesystem::path(o.out)};
    std::filesystem::create_directories(o.out);
    const uint64_t frames = play(o, dumper);
    if (!dumper.error().empty()) throw std::runtime_error(dumper.error());
    const auto &s = dumper.stats();
    err << "sprites: " << frames << " pictures, " << s.composites << " composites, " << s.known << " distinct, "
        << s.saved << " new files in " << o.out << '\n';
    return 0;
}
int runMapCommand(const std::vector<std::string> &args, std::ostream &, std::ostream &err) {
    const Options o = parse(args, "map", {"--keep", "--min-pictures"});
    LevelMapper::Options mapOptions;
    if (const auto keep = o.extra.find("--keep"); keep != o.extra.end()) {
        if (keep->second != "first" && keep->second != "last") throw std::invalid_argument("--keep must be first or last");
        mapOptions.lastSeen = keep->second == "last";
    }
    if (const auto min = o.extra.find("--min-pictures"); min != o.extra.end()) {
        const std::string &text = min->second;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), mapOptions.minPictures);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
            throw std::invalid_argument("--min-pictures expects a decimal count");
        }
    }
    LevelMapper mapper{std::filesystem::path(o.out), mapOptions};
    const uint64_t frames = play(o, mapper);
    mapper.finish();
    if (!mapper.error().empty()) throw std::runtime_error(mapper.error());
    err << "map: " << frames << " pictures, " << mapper.sections().size() << " sections\n";
    for (const auto &section : mapper.sections()) {
        err << "  " << section.file << ' ' << section.width << 'x' << section.height << " pictures "
            << section.firstPicture << '-' << section.lastPicture << '\n';
    }
    return 0;
}
} // namespace matnes::graphics
