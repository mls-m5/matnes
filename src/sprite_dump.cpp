#include "sprite_dump.h"

#include "png_writer.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <numeric>
#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
constexpr uint64_t fnvOffset = 1469598103934665603ull;
constexpr uint64_t fnvPrime = 1099511628211ull;

void mix(uint64_t &hash, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        hash ^= (value >> (8 * i)) & 0xffu;
        hash *= fnvPrime;
    }
}

std::string hex(uint64_t value, int digits) {
    char text[17];
    std::snprintf(text, sizeof text, "%0*llx", digits, static_cast<unsigned long long>(value));
    return text;
}

// Pixel value (0-3) of a sprite at (column, line) as drawn, flips applied.
unsigned pixelValue(const std::array<uint8_t, 16> &low, const std::array<uint8_t, 16> &high, uint8_t attributes,
                    unsigned height, unsigned column, unsigned line) {
    const unsigned row = (attributes & 0x80u) ? height - 1u - line : line;
    const unsigned bit = (attributes & 0x40u) ? column : 7u - column;
    return (((high[row] >> bit) & 1u) << 1) | ((low[row] >> bit) & 1u);
}
} // namespace

std::string SpriteDumper::Composite::name() const { return hex(shapeHash, 16) + '-' + hex(paletteHash, 8); }

SpriteDumper::SpriteDumper(std::filesystem::path folder) : _folder(std::move(folder)) {}

void SpriteDumper::spriteRow(const NesPpu &ppu, int scanline, const SpriteRow &row) {
    // A row fetched on line 239 would be drawn on line 240, never visible.
    if (scanline >= NesPpu::visibleLines - 1 || !(ppu.mask() & 0x10u) || row.row >= 16) return;
    Sprite *sprite = nullptr;
    for (Sprite &s : _sprites) {
        if (s.index == row.index && s.y == row.y && s.x == row.x && s.tile == row.tile && s.attributes == row.attributes &&
            s.height == row.height) {
            sprite = &s;
            break;
        }
    }
    if (!sprite) {
        Sprite fresh{row.index, row.y, row.tile, row.attributes, row.x, row.height};
        const auto &palette = ppu.paletteRam();
        for (unsigned i = 0; i < 3; ++i) fresh.colours[i] = palette[0x10u + (row.attributes & 3u) * 4u + 1u + i] & 0x3fu;
        _sprites.push_back(fresh);
        sprite = &_sprites.back();
    }
    sprite->low[row.row] = row.low;
    sprite->high[row.row] = row.high;
    sprite->rows = static_cast<uint16_t>(sprite->rows | (1u << row.row));
}

void SpriteDumper::picture(const NesPpu &) {
    const uint64_t pictureNumber = _stats.pictures++;
    _last.clear();
    // Fully transparent sprites (parked blanks) would only glue groups together.
    std::vector<Sprite> sprites;
    for (const Sprite &s : _sprites) {
        bool opaque = false;
        for (unsigned r = 0; r < s.height; ++r) opaque = opaque || s.low[r] != 0 || s.high[r] != 0;
        if (opaque) sprites.push_back(s);
    }
    _sprites.clear();
    std::sort(sprites.begin(), sprites.end(), [](const Sprite &a, const Sprite &b) { return a.index < b.index; });

    // Union-find over touching or overlapping boxes (screen top = y + 1).
    std::vector<std::size_t> parent(sprites.size());
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto find = [&](std::size_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    for (std::size_t a = 0; a < sprites.size(); ++a) {
        for (std::size_t b = a + 1; b < sprites.size(); ++b) {
            const int ax = sprites[a].x, ay = sprites[a].y, bx = sprites[b].x, by = sprites[b].y;
            if (ax <= bx + 8 && bx <= ax + 8 && ay <= by + sprites[b].height && by <= ay + sprites[a].height) {
                parent[find(a)] = find(b);
            }
        }
    }
    std::vector<std::vector<std::size_t>> groups(sprites.size());
    for (std::size_t i = 0; i < sprites.size(); ++i) groups[find(i)].push_back(i);

    for (const auto &group : groups) {
        if (group.empty()) continue;
        bool complete = true;
        int left = 1 << 20, top = 1 << 20, right = -1, bottom = -1;
        for (std::size_t i : group) {
            const Sprite &s = sprites[i];
            complete = complete && s.rows == static_cast<uint16_t>((1u << s.height) - 1u);
            left = std::min(left, int{s.x});
            top = std::min(top, s.y + 1);
            right = std::max(right, s.x + 8);
            bottom = std::max(bottom, s.y + 1 + s.height);
        }
        if (!complete) continue;
        ++_stats.composites;
        Composite c;
        c.width = static_cast<unsigned>(right - left);
        c.height = static_cast<unsigned>(bottom - top);
        c.indices.assign(static_cast<std::size_t>(c.width) * c.height, pngTransparentIndex);
        std::vector<uint8_t> values(c.indices.size(), 0);
        // Lower OAM index wins where sprites overlap, as on screen.
        for (std::size_t i : group) {
            const Sprite &s = sprites[i];
            for (unsigned line = 0; line < s.height; ++line) {
                for (unsigned column = 0; column < 8; ++column) {
                    const unsigned value = pixelValue(s.low, s.high, s.attributes, s.height, column, line);
                    if (value == 0) continue;
                    const auto at = static_cast<std::size_t>(s.y + 1 + line - top) * c.width + (s.x + column - left);
                    if (values[at] != 0) continue;
                    values[at] = static_cast<uint8_t>(value);
                    c.indices[at] = s.colours[value - 1];
                }
            }
        }
        uint64_t shape = fnvOffset, colours = fnvOffset;
        mix(shape, c.width);
        mix(shape, c.height);
        for (std::size_t at = 0; at < values.size(); ++at) {
            mix(shape, values[at]);
            mix(colours, c.indices[at]);
        }
        c.shapeHash = shape;
        c.paletteHash = static_cast<uint32_t>(colours ^ (colours >> 32));
        const std::string name = c.name();
        if (!_seen.insert(name).second) continue;
        ++_stats.known;

        std::ostringstream json;
        json << "{\n  \"shape\": \"" << hex(c.shapeHash, 16) << "\",\n  \"palette\": \"" << hex(c.paletteHash, 8)
             << "\",\n  \"firstPicture\": " << pictureNumber << ",\n  \"width\": " << c.width
             << ",\n  \"height\": " << c.height << ",\n  \"screenX\": " << left << ",\n  \"screenY\": " << top
             << ",\n  \"tiles\": [";
        for (std::size_t n = 0; n < group.size(); ++n) {
            const Sprite &s = sprites[group[n]];
            json << (n ? "," : "") << "\n    {\"oam\": " << int{s.index} << ", \"x\": " << s.x - left
                 << ", \"y\": " << s.y + 1 - top << ", \"tile\": " << int{s.tile} << ", \"height\": " << int{s.height}
                 << ", \"palette\": " << (s.attributes & 3) << ", \"hflip\": " << ((s.attributes & 0x40) ? "true" : "false")
                 << ", \"vflip\": " << ((s.attributes & 0x80) ? "true" : "false")
                 << ", \"behind\": " << ((s.attributes & 0x20) ? "true" : "false") << ", \"colours\": [" << int{s.colours[0]}
                 << ", " << int{s.colours[1]} << ", " << int{s.colours[2]} << "]}";
        }
        json << "\n  ]\n}\n";
        c.json = json.str();
        if (!_folder.empty() && _error.empty()) {
            // A failed write stops further files (the reason stays in error()):
            // the dump runs inside the PPU and must never stop the game.
            try {
                const auto png = _folder / (name + ".png");
                if (!std::filesystem::exists(png)) {
                    std::filesystem::create_directories(_folder);
                    writeNesPng(png.string(), c.width, c.height, c.indices);
                    std::ofstream out(_folder / (name + ".json"), std::ios::trunc);
                    out << c.json;
                    if (!out.flush()) throw std::runtime_error("cannot write " + (_folder / (name + ".json")).string());
                    ++_stats.saved;
                }
            } catch (const std::exception &e) {
                _error = e.what();
            }
        }
        _last.push_back(std::move(c));
    }
}
} // namespace matnes
