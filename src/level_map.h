#pragma once

#include "nes_ppu.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace matnes {
// Level map (graphics analysis, opt-in): pastes the background layer of every
// picture (no sprites, colours as drawn, so mid-frame bank and palette
// changes are kept) into large canvases by following the scroll.
//
// Per visible line the PPU reports the background colours and v / fine X at
// the line's start; from them each line gets the picture origin it shows in
// the 512x480 nametable space. The origin shared by most lines is the play
// field; lines with another origin (status bars behind a sprite-0 or IRQ
// split) are dropped, and screen lines that were split off at any time in a
// section never leave pixels in its map. Origins are unwrapped from one
// picture to the next (the delta modulo one screen, at most 64 pixels), so a
// level longer than two screens becomes one long map whatever the mirroring.
//
// A new section (canvas) starts after a picture without background, after a
// jump of the scroll, or when the picture no longer matches the previous one
// shifted by the scroll (a door or room change at the same scroll). Sections
// shorter than `minPictures` (fades, title flashes) are not written.
class LevelMapper final : public PpuObserver {
public:
    struct Options {
        bool lastSeen = false;      // Later pictures overwrite (default: first seen wins).
        unsigned minPictures = 30;  // Shorter sections are dropped.
        double maxMismatch = 0.5;   // Share of differing pixels that starts a new section.
    };
    // Finished sections go to `base`-NNN.png (base: path without .png); an
    // empty base keeps them in memory only (tests).
    LevelMapper(std::filesystem::path base, Options options);
    LevelMapper(std::filesystem::path base) : LevelMapper(std::move(base), Options{}) {}

    bool wantsBackground() const override { return true; }
    void backgroundLine(const NesPpu &ppu, int scanline, const uint8_t *colours, uint16_t v, uint8_t fineX) override;
    void picture(const NesPpu &ppu) override;
    // Writes the open section (if long enough). Call once at the end.
    void finish();

    struct Section {
        unsigned width = 0, height = 0;
        int left = 0, top = 0;       // World position of the image's corner.
        uint64_t firstPicture = 0, lastPicture = 0;
        std::vector<uint8_t> indices; // NES colour; pngTransparentIndex where never seen.
        std::string file;             // Written PNG, empty in memory-only mode.
    };
    const std::vector<Section> &sections() const { return _sections; }
    uint64_t pictures() const { return _pictureNumber; }
    const std::string &error() const { return _error; }
    // Origin of the play field in the last picture with a background (tests).
    int lastWorldX() const { return _worldX; }
    int lastWorldY() const { return _worldY; }

private:
    static constexpr int chunkSize = 64;
    struct Chunk {
        std::array<uint8_t, chunkSize * chunkSize> colour;
        std::array<uint8_t, chunkSize * chunkSize> line; // Screen line + 1 of the source; 0 = empty.
        Chunk() { colour.fill(0); line.fill(0); }
    };
    struct Line {
        std::array<uint8_t, 256> colours{};
        int originX = 0, originY = 0;
        bool valid = false;
    };
    void closeSection();
    void pasteLine(int x, int y, const std::array<uint8_t, 256> &colours, int screenLine);

    std::filesystem::path _base;
    Options _options;
    std::array<Line, 240> _lines{};
    std::array<Line, 240> _previous{};
    std::array<bool, 240> _previousBand{};
    bool _havePrevious = false;
    int _previousOriginX = 0, _previousOriginY = 0;
    int _worldX = 0, _worldY = 0;

    // Open section.
    std::unordered_map<int64_t, Chunk> _chunks;
    std::array<bool, 240> _splitLines{};
    uint64_t _sectionPictures = 0, _sectionFirst = 0;
    uint64_t _pictureNumber = 0;
    std::vector<Section> _sections;
    unsigned _written = 0;
    std::string _error;
};

// Hands every event to two observers (sprite dump and level map together).
class PpuObserverPair final : public PpuObserver {
public:
    PpuObserverPair(PpuObserver *first, PpuObserver *second) : _first(first), _second(second) {}
    void spriteRow(const NesPpu &ppu, int scanline, const SpriteRow &row) override {
        _first->spriteRow(ppu, scanline, row);
        _second->spriteRow(ppu, scanline, row);
    }
    bool wantsBackground() const override { return _first->wantsBackground() || _second->wantsBackground(); }
    void backgroundLine(const NesPpu &ppu, int scanline, const uint8_t *colours, uint16_t v, uint8_t fineX) override {
        _first->backgroundLine(ppu, scanline, colours, v, fineX);
        _second->backgroundLine(ppu, scanline, colours, v, fineX);
    }
    void picture(const NesPpu &ppu) override {
        _first->picture(ppu);
        _second->picture(ppu);
    }
private:
    PpuObserver *_first, *_second;
};
} // namespace matnes
