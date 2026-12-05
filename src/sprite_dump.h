#pragma once

#include "nes_ppu.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

namespace matnes {
// Sprite dump (graphics analysis, opt-in): collects the sprite rows the PPU
// really fetched during each picture, so mid-frame CHR bank switches and
// flicker multiplexing show the graphics as drawn. Per picture, sprites whose
// boxes touch or overlap are grouped into composites (union-find); each
// composite is keyed by a shape hash (size and 2-bit pixel values as drawn,
// flips included) and a palette hash (the actual colour of every pixel).
// Every new key is written once as SHAPE-PALETTE.png (transparent, NES
// colours) and SHAPE-PALETTE.json (tiles, offsets, first picture seen), so
// palette variants of a shape sort next to each other.
// Composites with a sprite that lost rows (more than eight on a line, bottom
// edge) are skipped: multiplexing shows them whole in another picture.
class SpriteDumper final : public PpuObserver {
public:
    explicit SpriteDumper(std::filesystem::path folder);

    void spriteRow(const NesPpu &ppu, int scanline, const SpriteRow &row) override;
    void picture(const NesPpu &ppu) override;

    struct Stats {
        uint64_t pictures = 0;
        uint64_t composites = 0; // Complete composites seen (with repeats).
        uint64_t saved = 0;      // New files written.
        uint64_t known = 0;      // Distinct keys, including files already present.
    };
    const Stats &stats() const { return _stats; }
    const std::filesystem::path &folder() const { return _folder; }
    // The first write error; no further files are written after one.
    const std::string &error() const { return _error; }

    // One drawn composite, exposed for tests.
    struct Composite {
        unsigned width = 0, height = 0;
        std::vector<uint8_t> indices; // NES colour per pixel; pngTransparentIndex where empty.
        uint64_t shapeHash = 0;
        uint32_t paletteHash = 0;
        std::string json;
        std::string name() const;
    };
    // New composites of the picture just completed (cleared on the next picture).
    const std::vector<Composite> &lastComposites() const { return _last; }

private:
    struct Sprite {
        uint8_t index, y, tile, attributes, x, height;
        std::array<uint8_t, 16> low{}, high{};
        uint16_t rows = 0;
        std::array<uint8_t, 3> colours{};
    };
    std::filesystem::path _folder;
    std::vector<Sprite> _sprites;
    std::unordered_set<std::string> _seen;
    std::vector<Composite> _last;
    Stats _stats;
    std::string _error;
};
} // namespace matnes
