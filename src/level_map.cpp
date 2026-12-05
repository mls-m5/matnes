#include "level_map.h"

#include "png_writer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace matnes {
namespace {
int modulo(int value, int m) { return ((value % m) + m) % m; }
int wrapDelta(int delta, int m) {
    delta = modulo(delta, m);
    return delta >= m / 2 ? delta - m : delta;
}
int floorDiv(int value, int d) { return value >= 0 ? value / d : -((-value + d - 1) / d); }
int64_t chunkKey(int cx, int cy) { return (static_cast<int64_t>(cy) << 32) ^ static_cast<uint32_t>(cx); }
constexpr int maxJump = 64;               // Pixels per picture; more is a jump.
constexpr unsigned minCompared = 1024;    // Pixels needed before a mismatch counts.
constexpr uint64_t maxPixels = 64ull << 20;
} // namespace

LevelMapper::LevelMapper(std::filesystem::path base, Options options) : _base(std::move(base)), _options(options) {
    if (_base.extension() == ".png") _base.replace_extension();
}

void LevelMapper::backgroundLine(const NesPpu &, int scanline, const uint8_t *colours, uint16_t v, uint8_t fineX) {
    if (scanline < 0 || scanline >= NesPpu::visibleLines) return;
    Line &line = _lines[static_cast<std::size_t>(scanline)];
    std::memcpy(line.colours.data(), colours, line.colours.size());
    const int coarseX = v & 31, coarseY = (v >> 5) & 31, table = (v >> 10) & 3, fineY = (v >> 12) & 7;
    bool shown = false;
    for (uint8_t c : line.colours) shown = shown || c != 0xffu;
    line.valid = shown && coarseY < 30; // Rows 30/31 are attribute bytes, not a level.
    // v already holds the two tiles fetched ahead at the end of the previous line.
    line.originX = modulo((table & 1) * 256 + coarseX * 8 + fineX - 16, 512);
    line.originY = modulo(((table >> 1) & 1) * 240 + coarseY * 8 + fineY - scanline, 480);
}

// One screen line at world (x, y): one chunk lookup per 64-pixel run.
void LevelMapper::pasteLine(int x, int y, const std::array<uint8_t, 256> &colours, int screenLine) {
    const int cy = floorDiv(y, chunkSize);
    const int row = (y - cy * chunkSize) * chunkSize;
    for (int column = 0; column < 256;) {
        const int cx = floorDiv(x + column, chunkSize);
        const int end = std::min(256, (cx + 1) * chunkSize - x);
        Chunk *chunk = nullptr;
        for (; column < end; ++column) {
            const uint8_t colour = colours[static_cast<std::size_t>(column)];
            if (colour == 0xffu) continue;
            if (!chunk) chunk = &_chunks[chunkKey(cx, cy)];
            const auto at = static_cast<std::size_t>(row + (x + column - cx * chunkSize));
            const uint8_t source = chunk->line[at];
            if (source == 0 || _options.lastSeen || _splitLines[source - 1u]) {
                chunk->colour[at] = colour;
                chunk->line[at] = static_cast<uint8_t>(screenLine + 1);
            }
        }
    }
}

void LevelMapper::picture(const NesPpu &) {
    const uint64_t number = _pictureNumber++;
    // The play field: the origin most lines share.
    std::map<std::pair<int, int>, int> counts;
    for (const Line &line : _lines) {
        if (line.valid) ++counts[{line.originX, line.originY}];
    }
    std::pair<int, int> best{0, 0};
    int bestCount = 0;
    for (const auto &[origin, count] : counts) {
        if (count > bestCount) {
            best = origin;
            bestCount = count;
        }
    }
    std::array<bool, 240> band{};
    int firstColour = -1;
    bool varied = false;
    for (std::size_t y = 0; y < _lines.size(); ++y) {
        const Line &line = _lines[y];
        band[y] = line.valid && line.originX == best.first && line.originY == best.second;
        if (!band[y]) continue;
        for (uint8_t c : line.colours) {
            if (c == 0xffu) continue;
            if (firstColour < 0) firstColour = c;
            varied = varied || c != firstColour;
        }
    }
    if (bestCount == 0 || !varied) {
        // No background, or one flat colour (blank or faded out): a break.
        closeSection();
        _havePrevious = false;
        for (Line &line : _lines) line.valid = false;
        return;
    }

    bool fresh = !_havePrevious;
    int dx = 0, dy = 0;
    if (!fresh) {
        // Modulo one screen: the true motion whatever the mirroring (with
        // two screens side by side or stacked the image repeats every 256/240).
        dx = wrapDelta(best.first - _previousOriginX, 256);
        dy = wrapDelta(best.second - _previousOriginY, 240);
        fresh = std::abs(dx) > maxJump || std::abs(dy) > maxJump;
    }
    if (!fresh) {
        // The same place shows the same pixels as in the previous picture?
        unsigned compared = 0, differing = 0;
        for (int y = 0; y < 240; ++y) {
            const int py = y + dy;
            if (!band[static_cast<std::size_t>(y)] || py < 0 || py >= 240 || !_previousBand[static_cast<std::size_t>(py)]) {
                continue;
            }
            const auto &now = _lines[static_cast<std::size_t>(y)].colours;
            const auto &before = _previous[static_cast<std::size_t>(py)].colours;
            for (int x = std::max(0, -dx); x < 256 && x + dx < 256; ++x) {
                const uint8_t a = now[static_cast<std::size_t>(x)], b = before[static_cast<std::size_t>(x + dx)];
                if (a == 0xffu || b == 0xffu) continue;
                ++compared;
                differing += a != b ? 1u : 0u;
            }
        }
        fresh = compared >= minCompared && differing > _options.maxMismatch * compared;
    }
    if (fresh) {
        closeSection();
        _worldX = 0;
        _worldY = 0;
        _sectionFirst = number;
    } else {
        _worldX += dx;
        _worldY += dy;
    }
    for (std::size_t y = 0; y < _lines.size(); ++y) {
        if (_lines[y].valid && !band[y]) _splitLines[y] = true;
    }
    for (int y = 0; y < 240; ++y) {
        if (!band[static_cast<std::size_t>(y)]) continue;
        pasteLine(_worldX, _worldY + y, _lines[static_cast<std::size_t>(y)].colours, y);
    }
    ++_sectionPictures;
    _previous = _lines;
    _previousBand = band;
    _previousOriginX = best.first;
    _previousOriginY = best.second;
    _havePrevious = true;
    for (Line &line : _lines) line.valid = false;
}

void LevelMapper::closeSection() {
    const bool keep = _sectionPictures >= _options.minPictures && !_chunks.empty();
    if (keep) {
        // Bounds of the kept pixels (never from lines that were split off).
        int left = 1 << 30, top = 1 << 30, right = -(1 << 30), bottom = -(1 << 30);
        const auto kept = [&](const Chunk &chunk, std::size_t at) {
            return chunk.line[at] != 0 && !_splitLines[chunk.line[at] - 1u];
        };
        for (const auto &[key, chunk] : _chunks) {
            const auto cx = static_cast<int32_t>(static_cast<uint32_t>(key));
            const auto cy = static_cast<int32_t>((key ^ static_cast<uint32_t>(cx)) >> 32);
            for (int y = 0; y < chunkSize; ++y) {
                for (int x = 0; x < chunkSize; ++x) {
                    if (!kept(chunk, static_cast<std::size_t>(y * chunkSize + x))) continue;
                    left = std::min(left, cx * chunkSize + x);
                    right = std::max(right, cx * chunkSize + x + 1);
                    top = std::min(top, cy * chunkSize + y);
                    bottom = std::max(bottom, cy * chunkSize + y + 1);
                }
            }
        }
        if (right > left && static_cast<uint64_t>(right - left) * static_cast<uint64_t>(bottom - top) <= maxPixels) {
            Section section;
            section.left = left;
            section.top = top;
            section.width = static_cast<unsigned>(right - left);
            section.height = static_cast<unsigned>(bottom - top);
            section.firstPicture = _sectionFirst;
            section.lastPicture = _sectionFirst + _sectionPictures - 1;
            section.indices.assign(static_cast<std::size_t>(section.width) * section.height, pngTransparentIndex);
            for (const auto &[key, chunk] : _chunks) {
                const auto cx = static_cast<int32_t>(static_cast<uint32_t>(key));
                const auto cy = static_cast<int32_t>((key ^ static_cast<uint32_t>(cx)) >> 32);
                for (int y = 0; y < chunkSize; ++y) {
                    for (int x = 0; x < chunkSize; ++x) {
                        const auto at = static_cast<std::size_t>(y * chunkSize + x);
                        if (!kept(chunk, at)) continue;
                        const auto out = static_cast<std::size_t>(cy * chunkSize + y - top) * section.width +
                                         static_cast<std::size_t>(cx * chunkSize + x - left);
                        section.indices[out] = chunk.colour[at];
                    }
                }
            }
            if (!_base.empty() && _error.empty()) {
                char suffix[16];
                std::snprintf(suffix, sizeof suffix, "-%03u.png", ++_written);
                section.file = _base.string() + suffix;
                try {
                    if (_base.has_parent_path()) std::filesystem::create_directories(_base.parent_path());
                    writeNesPng(section.file, section.width, section.height, section.indices);
                } catch (const std::exception &e) {
                    _error = e.what();
                    section.file.clear();
                }
                section.indices.clear(); // Written: no need to keep the pixels.
                section.indices.shrink_to_fit();
            }
            _sections.push_back(std::move(section));
        } else if (right > left) {
            _error = "a section is larger than 64 Mpixels; not written";
        }
    }
    _chunks.clear();
    _splitLines.fill(false);
    _sectionPictures = 0;
}

void LevelMapper::finish() {
    closeSection();
    _havePrevious = false;
    if (_base.empty() || !_error.empty()) return;
    std::ostringstream json;
    json << "{\n  \"pictures\": " << _pictureNumber << ",\n  \"sections\": [";
    for (std::size_t i = 0; i < _sections.size(); ++i) {
        const Section &s = _sections[i];
        json << (i ? "," : "") << "\n    {\"file\": \"" << std::filesystem::path(s.file).filename().string()
             << "\", \"width\": " << s.width << ", \"height\": " << s.height << ", \"firstPicture\": " << s.firstPicture
             << ", \"lastPicture\": " << s.lastPicture << "}";
    }
    json << "\n  ]\n}\n";
    const std::string path = _base.string() + ".json";
    std::ofstream out(path, std::ios::trunc);
    out << json.str();
    if (!out.flush()) _error = "cannot write " + path;
}
} // namespace matnes
