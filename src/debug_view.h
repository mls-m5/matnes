#pragma once

#include "machine.h"
#include "nes_ppu.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// DBG2: debugger panels shared by the native window and the web side panel.
// Everything is read through side-effect-free views (peek, peekVram, OAM,
// palette RAM, mapper/APU inspection); nothing here clocks the machine or
// touches emulated state, except RamSearch locks (explicit debugger writes).
namespace matnes::debugview {

struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba; // width * height * 4
    Image() = default;
    Image(int w, int h);
    void fill(int x, int y, int w, int h, const ScreenFrames::Pixel &colour);
    void put(int x, int y, const ScreenFrames::Pixel &colour);
};

// Both pattern tables side by side (256x128), coloured with `palette` 0..7.
Image patternTables(const NesPpu &ppu, uint8_t palette);
// The four nametables as 512x480 with the scroll window (from t and fine X)
// outlined, wrapping at the edges.
Image nametables(const NesPpu &ppu);
// 32 palette RAM entries as 16x2 swatches of `cell` pixels.
Image paletteSwatches(const NesPpu &ppu, int cell = 16);

std::string cpuText(const Machine &machine);
std::string ppuText(const NesPpu &ppu);
std::string oamText(const NesPpu &ppu);   // 64 lines: index Y tile attr X.
std::string mapperText(const Machine &machine);
std::string apuText(const Machine &machine);

// Internal RAM ($0000..07FF) snapshot.
using Ram = std::array<uint8_t, 2048>;
Ram readRam(const Machine &machine);
// Hex dump of RAM; bytes that differ from `previous` are wrapped in [..].
std::string ramText(const Ram &now, const Ram *previous, uint16_t start = 0, uint16_t length = 2048);

// RAM search over internal RAM: start with every address, then keep only those
// whose value compared to the previous snapshot matches the filter.
class RamSearch {
public:
    enum class Filter { Changed, Unchanged, Increased, Decreased, Equals };
    void start(const Ram &ram);
    void filter(const Ram &ram, Filter filter, uint8_t value = 0);
    const std::vector<uint16_t> &candidates() const { return _candidates; }
    const Ram &previous() const { return _previous; }
    bool started() const { return _started; }

    // Value locks, applied by apply() between pictures (debugger writes).
    void lock(uint16_t address, uint8_t value) { _locks[address & 0x7ffu] = value; }
    void unlock(uint16_t address) { _locks.erase(address & 0x7ffu); }
    const std::map<uint16_t, uint8_t> &locks() const { return _locks; }
    void apply(Machine &machine) const;

private:
    bool _started = false;
    Ram _previous{};
    std::vector<uint16_t> _candidates;
    std::map<uint16_t, uint8_t> _locks;
};
std::optional<RamSearch::Filter> parseFilter(std::string_view name);

// A tiny own 5x7 font (in 6x8 cells) for native panels; lower case is shown
// in upper case and unknown characters as '?'.
void drawText(Image &image, int x, int y, std::string_view text, const ScreenFrames::Pixel &colour, int scale = 1);
} // namespace matnes::debugview
