#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace matnes {
// Battery save files for native frontends and tools (the web keeps the bytes
// in IndexedDB keyed by the PRG+CHR CRC instead).
//
// "Game.nes" saves as "Game.sav" next to it; any other name, e.g. a zip,
// gets ".sav" appended ("Game.zip" -> "Game.zip.sav").
std::filesystem::path saveRamPath(const std::filesystem::path &romPath);
// The file's bytes, or nothing if it does not exist. Throws on read errors.
std::optional<std::vector<uint8_t>> readSaveRam(const std::filesystem::path &path);
// Writes through a temporary file and a rename, so a crash never leaves a
// half-written save. Throws std::runtime_error on failure.
void writeSaveRam(const std::filesystem::path &path, std::span<const uint8_t> bytes);
} // namespace matnes
