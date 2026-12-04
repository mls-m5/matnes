#include "state_tools.h"

#include "nes_ppu.h"
#include "savestate.h"

#include <charconv>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>

namespace matnes::statetools {
namespace {
std::string hex(unsigned value, int digits) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setw(digits) << std::setfill('0') << value;
    return out.str();
}

const NesPpu &ppuOf(const Machine &machine) {
    const auto *ppu = dynamic_cast<const NesPpu *>(&machine.ppuClock());
    if (!ppu) throw std::logic_error("state tools need the NES PPU");
    return *ppu;
}

std::string readFile(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    return {std::istreambuf_iterator<char>(in), {}};
}

void writeFile(const std::filesystem::path &path, const std::string &bytes) {
    const auto temporary = path.string() + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << bytes;
        if (!out.flush()) throw std::runtime_error("cannot write " + temporary);
    }
    std::filesystem::rename(temporary, path);
}

uint64_t number(const std::string &text) {
    uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        throw std::invalid_argument("expected a decimal number: " + text);
    }
    return value;
}

// Byte-by-byte differences of one area, at most `limit` lines.
template <typename Read>
void diffBytes(std::ostream &out, const char *area, unsigned base, unsigned length, Read read, std::size_t limit) {
    std::size_t shown = 0, total = 0;
    for (unsigned i = 0; i < length; ++i) {
        const auto [a, b] = read(i);
        if (a == b) continue;
        if (++total <= limit) out << area << ' ' << hex(base + i, 4) << ": " << hex(a, 2) << " -> " << hex(b, 2) << '\n';
        ++shown;
    }
    if (total > limit) out << area << ": ... " << (total - limit) << " more\n";
}

std::unique_ptr<Machine> machineFor(const std::string &romPath, const std::string &state) {
    const auto info = inspectSavestate(state);
    auto machine = std::make_unique<Machine>(cartrige::loadRom(romPath), info.region);
    loadMachineState(*machine, state);
    return machine;
}

struct Args {
    std::string action;
    std::optional<std::string> rom, out, ppm, dir;
    std::vector<std::string> states;
    uint64_t frames = 0;
    std::optional<Region> region;
};

Args parse(const std::vector<std::string> &args) {
    if (args.empty()) throw std::invalid_argument("state needs save|load|info|diff|dump");
    Args a;
    a.action = args[0];
    for (std::size_t i = 1; i < args.size(); i += 2) {
        if (i + 1 >= args.size()) throw std::invalid_argument("missing value for " + args[i]);
        const std::string &option = args[i], &value = args[i + 1];
        if (option == "--rom" && !a.rom) a.rom = value;
        else if (option == "--out" && !a.out) a.out = value;
        else if (option == "--ppm" && !a.ppm) a.ppm = value;
        else if (option == "--dir" && !a.dir) a.dir = value;
        else if (option == "--state") a.states.push_back(value);
        else if (option == "--frames") a.frames = number(value);
        else if (option == "--region" && !a.region) {
            a.region = parseRegion(value);
            if (!a.region) throw std::invalid_argument("--region must be ntsc or pal");
        } else {
            throw std::invalid_argument("unknown or repeated option: " + option);
        }
    }
    return a;
}

void runPictures(Machine &machine, uint64_t pictures) {
    for (uint64_t i = 0; i < pictures; ++i) {
        if (!machine.runUntilFrame(2 * 33248)) throw std::runtime_error("no picture within the cycle budget");
    }
}

void writePpm(const Machine &machine, const std::string &path) {
    std::ostringstream out;
    out << "P6\n256 240\n255\n";
    for (const auto &pixel : ppuOf(machine).frames().completed()) out.write(reinterpret_cast<const char *>(pixel.data()), 3);
    writeFile(path, out.str());
}
} // namespace

std::string diffMachines(const Machine &a, const Machine &b, std::size_t limit) {
    std::ostringstream out;
    const auto &ca = a.cpu(), &cb = b.cpu();
    const auto reg = [&](const char *name, unsigned x, unsigned y, int digits) {
        if (x != y) out << "CPU " << name << ": " << hex(x, digits) << " -> " << hex(y, digits) << '\n';
    };
    reg("PC", ca.PC(), cb.PC(), 4);
    reg("A", ca.A(), cb.A(), 2);
    reg("X", ca.X(), cb.X(), 2);
    reg("Y", ca.Y(), cb.Y(), 2);
    reg("P", ca.status(), cb.status(), 2);
    reg("SP", ca.stack(), cb.stack(), 2);
    if (a.clocks().cpuCycles != b.clocks().cpuCycles) {
        out << "CPU cycles: " << a.clocks().cpuCycles << " -> " << b.clocks().cpuCycles << '\n';
    }
    diffBytes(out, "RAM", 0, 0x800, [&](unsigned i) {
        return std::pair{a.peek(static_cast<uint16_t>(i)).value_or(0), b.peek(static_cast<uint16_t>(i)).value_or(0)};
    }, limit);
    diffBytes(out, "PRG-RAM", 0x6000, 0x2000, [&](unsigned i) {
        const auto address = static_cast<uint16_t>(0x6000 + i);
        return std::pair{a.peek(address).value_or(0), b.peek(address).value_or(0)};
    }, limit);
    const NesPpu &pa = ppuOf(a), &pb = ppuOf(b);
    const auto ppuReg = [&](const char *name, unsigned x, unsigned y, int digits) {
        if (x != y) out << "PPU " << name << ": " << hex(x, digits) << " -> " << hex(y, digits) << '\n';
    };
    ppuReg("CTRL", pa.control(), pb.control(), 2);
    ppuReg("MASK", pa.mask(), pb.mask(), 2);
    ppuReg("STATUS", pa.status(), pb.status(), 2);
    ppuReg("v", pa.scroll().v, pb.scroll().v, 4);
    ppuReg("t", pa.scroll().t, pb.scroll().t, 4);
    ppuReg("x", pa.scroll().x, pb.scroll().x, 1);
    ppuReg("OAMADDR", pa.oamAddress(), pb.oamAddress(), 2);
    diffBytes(out, "PALETTE", 0x3f00, 32, [&](unsigned i) { return std::pair{pa.paletteRam()[i], pb.paletteRam()[i]}; },
              limit);
    diffBytes(out, "OAM", 0, 256, [&](unsigned i) { return std::pair{pa.oam()[i], pb.oam()[i]}; }, limit);
    diffBytes(out, "CIRAM", 0, 2048, [&](unsigned i) { return std::pair{pa.ciram()[i], pb.ciram()[i]}; }, limit);
    const std::string ma = a.cartridge().describeMapper(), mb = b.cartridge().describeMapper();
    if (ma != mb) out << "MAPPER: " << ma << "\n    -> " << mb << '\n';
    return out.str();
}

std::vector<std::filesystem::path> dumpAreas(const Machine &machine, const std::filesystem::path &directory) {
    std::filesystem::create_directories(directory);
    std::vector<std::filesystem::path> written;
    const auto write = [&](const char *name, const std::string &bytes) {
        const auto path = directory / name;
        writeFile(path, bytes);
        written.push_back(path);
    };
    std::string ram;
    for (uint16_t i = 0; i < 0x800; ++i) ram.push_back(static_cast<char>(machine.peek(i).value_or(0)));
    write("ram.bin", ram);
    if (machine.peek(0x6000)) {
        std::string prg;
        for (unsigned i = 0; i < 0x2000; ++i) {
            prg.push_back(static_cast<char>(machine.peek(static_cast<uint16_t>(0x6000 + i)).value_or(0)));
        }
        write("prg-ram.bin", prg);
    }
    const NesPpu &ppu = ppuOf(machine);
    write("vram.bin", std::string(ppu.ciram().begin(), ppu.ciram().end()));
    write("oam.bin", std::string(ppu.oam().begin(), ppu.oam().end()));
    write("palette.bin", std::string(ppu.paletteRam().begin(), ppu.paletteRam().end()));
    if (machine.cartridge().rom().charRomData.empty()) {
        std::string chr;
        for (uint16_t i = 0; i < 0x2000; ++i) chr.push_back(static_cast<char>(ppu.peekVram(i)));
        write("chr-ram.bin", chr);
    }
    return written;
}

int run(const std::vector<std::string> &raw, std::ostream &out, std::ostream &err) {
    const Args a = parse(raw);
    if (a.action == "info") {
        if (a.states.size() != 1) throw std::invalid_argument("info takes one --state");
        const auto info = inspectSavestate(readFile(a.states[0]));
        out << "version " << info.version << "\nrom-crc " << hex(info.romCrc, 8) << "\nregion "
            << regionName(info.region) << '\n';
        if (!info.writer.empty()) out << "written-by " << info.writer << '\n';
        for (const auto &[tag, length] : info.sections) out << "section '" << tag << "' " << length << " bytes\n";
        return 0;
    }
    if (!a.rom) throw std::invalid_argument(a.action + " needs --rom");
    if (a.action == "save") {
        if (!a.out || a.frames == 0 || !a.states.empty()) throw std::invalid_argument("save needs --frames N and --out FILE");
        Machine machine(cartrige::loadRom(*a.rom), a.region);
        runPictures(machine, a.frames);
        writeFile(*a.out, saveMachineState(machine));
        err << "saved after " << a.frames << " pictures: " << *a.out << " hash " << hex(static_cast<unsigned>(machineHash(machine) >> 32), 8)
            << hex(static_cast<unsigned>(machineHash(machine)), 8) << '\n';
        return 0;
    }
    if (a.action == "load") {
        if (a.states.size() != 1) throw std::invalid_argument("load takes one --state");
        auto machine = machineFor(*a.rom, readFile(a.states[0]));
        runPictures(*machine, a.frames);
        if (a.ppm) writePpm(*machine, *a.ppm);
        out << "pc " << hex(machine->cpu().PC(), 4) << " pictures " << machine->ppuClock().frameNumber() << " hash "
            << hex(static_cast<unsigned>(machineHash(*machine) >> 32), 8)
            << hex(static_cast<unsigned>(machineHash(*machine)), 8) << '\n';
        return 0;
    }
    if (a.action == "diff") {
        if (a.states.size() != 2) throw std::invalid_argument("diff takes two --state files");
        const auto first = machineFor(*a.rom, readFile(a.states[0]));
        const auto second = machineFor(*a.rom, readFile(a.states[1]));
        const std::string text = diffMachines(*first, *second);
        out << (text.empty() ? "no differences\n" : text);
        return 0;
    }
    if (a.action == "dump") {
        if (a.states.size() != 1 || !a.dir) throw std::invalid_argument("dump takes one --state and --dir DIR");
        const auto machine = machineFor(*a.rom, readFile(a.states[0]));
        for (const auto &path : dumpAreas(*machine, *a.dir)) {
            out << path.string() << ' ' << std::filesystem::file_size(path) << " bytes\n";
        }
        return 0;
    }
    throw std::invalid_argument("unknown state action: " + a.action);
}
} // namespace matnes::statetools
