#include "nrom.h"

#include <emscripten/emscripten.h>
#include <exception>
#include <memory>
#include <sstream>
#include <string>

namespace {

std::unique_ptr<matnes::NromMachine> machine;
std::string error;
constexpr unsigned maxRomSize = 8 * 1024 * 1024;
constexpr unsigned maxBatch = 30000;

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE int matnes_load(const char *data, unsigned size) {
    machine.reset();
    error.clear();
    if (!data || size < 16 || size > maxRomSize) {
        error = "Invalid ROM file size";
        return 0;
    }
    try {
        std::istringstream input(std::string(data, size), std::ios::binary);
        machine = std::make_unique<matnes::NromMachine>(matnes::cartrige::loadRom(input));
        return 1;
    }
    catch (const std::exception &e) {
        error = e.what();
        return 0;
    }
}

EMSCRIPTEN_KEEPALIVE int matnes_tick(unsigned ticks) {
    if (!machine || ticks > maxBatch || !error.empty()) {
        return -1;
    }
    try {
        for (unsigned i = 0; i < ticks; ++i) {
            machine->tick();
        }
        return static_cast<int>(ticks);
    }
    catch (const std::exception &e) {
        error = e.what();
        return -1;
    }
}

EMSCRIPTEN_KEEPALIVE unsigned matnes_pc() {
    return machine ? machine->cpu().PC() : 0;
}

EMSCRIPTEN_KEEPALIVE unsigned matnes_accumulator() {
    return machine ? machine->cpu().A() : 0;
}

EMSCRIPTEN_KEEPALIVE unsigned matnes_read_ram(unsigned address) {
    return machine && address < 0x800 ? machine->cpu().ramBig(address) : 0;
}

EMSCRIPTEN_KEEPALIVE const char *matnes_error() {
    return error.c_str();
}

} // extern "C"
