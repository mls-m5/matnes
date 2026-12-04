#include "battery_saver.h"

#include "save_ram.h"

#include <exception>

namespace matnes {

std::string BatterySaver::attach(const std::filesystem::path &romBase, double now) {
    _path.reset();
    _lastFlush = now;
    if (!_session.loaded() || !_session.hasBatteryRam()) return {};
    _path = saveRamPath(romBase);
    try {
        const auto bytes = readSaveRam(*_path);
        if (!bytes) return "battery save " + _path->string() + " (new)";
        if (!_session.loadBatteryRam(*bytes)) {
            // Probably another game's file: never overwrite it.
            const std::string message = "battery save " + _path->string() + " has " + std::to_string(bytes->size()) +
                                        " bytes, the board " + std::to_string(_session.batteryRam().size()) +
                                        "; not loaded and not overwritten";
            _path.reset();
            return message;
        }
        return "battery save " + _path->string() + " loaded";
    } catch (const std::exception &error) {
        _path.reset(); // Unreadable: do not replace it either.
        return std::string("battery save not loaded: ") + error.what();
    }
}

std::string BatterySaver::flush() {
    if (!_path || !_session.loaded() || !_session.batteryRamDirty()) return {};
    try {
        writeSaveRam(*_path, _session.batteryRam());
        _session.markBatteryRamSaved();
        return "battery save " + _path->string() + " written";
    } catch (const std::exception &error) {
        return std::string("battery save not written: ") + error.what();
    }
}

std::string BatterySaver::tick(double now) {
    if (!_path || now - _lastFlush < _interval) return {};
    _lastFlush = now;
    return flush();
}

} // namespace matnes
