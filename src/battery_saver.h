#pragma once

#include "emulator_session.h"

#include <filesystem>
#include <optional>
#include <string>

namespace matnes {
// Native battery saves for the window and the console launcher (docs/save-ram.md):
// attach() after a load reads the .sav into a board with battery RAM, flush()
// writes it when the game changed it, and tick() flushes about every
// `interval` seconds of play. Messages ("" when nothing happened) are for
// stderr and the menu; write errors become messages, never exceptions, so a
// full disk does not stop the game.
class BatterySaver {
public:
    explicit BatterySaver(EmulatorSession &session, double interval = 10.0) : _session(session), _interval(interval) {}

    // The session has just loaded a game whose files live next to `romBase`
    // (FILE.nes -> FILE.sav, FILE.zip -> FILE.zip.sav). Boards without a
    // battery are left alone.
    std::string attach(const std::filesystem::path &romBase, double now);
    // Writes the RAM if it changed since the last write (unload, quit, return
    // to the ROM list, mode restart).
    std::string flush();
    // flush() once `interval` seconds have passed since the last write.
    std::string tick(double now);
    // Forget the file (after flush(), before the session unloads).
    void detach() { _path.reset(); }

    const std::optional<std::filesystem::path> &path() const { return _path; }

private:
    EmulatorSession &_session;
    double _interval;
    double _lastFlush = 0;
    std::optional<std::filesystem::path> _path;
};
} // namespace matnes
