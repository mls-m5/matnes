#include "savestate.h"

#include "matnes_version.h"

#include "nes_ppu.h"

namespace matnes {
namespace {
constexpr std::string_view magic = "MNSS";

uint32_t romCrc(const Machine &machine) { return prgChrCrc32(machine.cartridge().rom()); }

std::string hex32(uint32_t value) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string text(8, '0');
    for (int i = 7; i >= 0; --i, value >>= 4) text[static_cast<std::size_t>(i)] = digits[value & 15u];
    return text;
}

// Reads and checks the header; returns the reader positioned at the sections.
StateReader header(std::string_view state, SavestateInfo &info) {
    StateReader in(state);
    if (state.substr(0, 4) != magic) throw StateError("not a matnes savestate (missing MNSS header)");
    (void)in.raw(4);
    info.version = in.u16();
    if (info.version < oldestSavestateVersion || info.version > savestateVersion) {
        throw StateError("savestate format version " + std::to_string(info.version) + " is not supported (" +
                         std::to_string(oldestSavestateVersion) + "-" + std::to_string(savestateVersion) + " are)");
    }
    in.setVersion(info.version);
    info.romCrc = in.u32();
    const auto region = in.u8();
    if (region > 1) throw StateError("savestate has an unknown region");
    info.region = static_cast<Region>(region);
    // Optional informational section with the writing matnes version.
    if (in.remaining() >= 4 && state.substr(state.size() - in.remaining(), 4) == "INFO") {
        auto section = in.section("INFO");
        info.writer = std::string(section.raw(section.remaining()));
    }
    return in;
}
} // namespace

std::string saveMachineState(const Machine &machine) {
    StateWriter out;
    out.raw(magic);
    out.u16(savestateVersion);
    out.u32(romCrc(machine));
    out.u8(static_cast<uint8_t>(machine.timing().region));
    out.beginSection("INFO");
    out.raw(std::string("matnes ") + version);
    out.endSection();
    machine.saveState(out);
    return out.data();
}

void loadMachineState(Machine &machine, std::string_view state) {
    SavestateInfo info;
    StateReader in = header(state, info);
    if (info.romCrc != romCrc(machine)) {
        throw StateError("savestate belongs to another ROM (PRG+CHR CRC32 " + hex32(info.romCrc) + ", loaded " +
                         hex32(romCrc(machine)) + ")");
    }
    if (info.region != machine.timing().region) {
        throw StateError(std::string("savestate was made on a ") + regionName(info.region) + " machine, this one is " +
                         regionName(machine.timing().region));
    }
    // Components validate as they parse, but a later section can still fail:
    // keep a snapshot and roll back so a failed load changes nothing.
    const std::string backup = saveMachineState(machine);
    try {
        machine.loadState(in);
    } catch (...) {
        SavestateInfo ignored;
        StateReader restore = header(backup, ignored);
        machine.loadState(restore);
        throw;
    }
}

SavestateInfo inspectSavestate(std::string_view state) {
    SavestateInfo info;
    StateReader in = header(state, info);
    for (const char *tag : {"CPU ", "MACH", "PPU ", "APU ", "MAPR", "CTRL"}) {
        auto section = in.section(tag);
        info.sections.emplace_back(tag, static_cast<uint32_t>(section.remaining()));
    }
    in.finish();
    return info;
}

uint64_t machineHash(const Machine &machine) {
    uint64_t hash = 0xcbf29ce484222325ull;
    const auto mix = [&hash](uint8_t byte) {
        hash ^= byte;
        hash *= 0x100000001b3ull;
    };
    for (uint16_t address = 0; address < 0x800; ++address) mix(machine.peek(address).value_or(0));
    if (const auto *ppu = dynamic_cast<const NesPpu *>(&machine.ppuClock())) {
        for (const auto colour : ppu->completedIndices()) mix(colour);
    }
    return hash;
}
} // namespace matnes
