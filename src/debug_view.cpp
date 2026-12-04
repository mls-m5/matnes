#include "debug_view.h"

#include "apu2a03.h"

#include <iomanip>
#include <sstream>

namespace matnes::debugview {
namespace {
std::string hex(unsigned value, int digits) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setw(digits) << std::setfill('0') << value;
    return out.str();
}

const ScreenFrames::Pixel &colour(uint8_t index) { return nesRgbPalette()[index & 0x3fu]; }

// 5x7 glyph rows, most significant of five bits leftmost.
struct Glyph {
    char c;
    const char *rows; // 7 groups of 5 '0'/'1'.
};
constexpr Glyph glyphs[] = {
    {'0', "01110100011001110101110011000101110"}, {'1', "00100011000010000100001000010001110"},
    {'2', "01110100010000100110010001000011111"}, {'3', "11110000010000101110000010000111110"},
    {'4', "00010001100101010010111110001000010"}, {'5', "11111100001111000001000011000101110"},
    {'6', "00110010001000011110100011000101110"}, {'7', "11111000010001000100010000100001000"},
    {'8', "01110100011000101110100011000101110"}, {'9', "01110100011000101111000010001001100"},
    {'A', "01110100011000111111100011000110001"}, {'B', "11110100011000111110100011000111110"},
    {'C', "01110100011000010000100001000101110"}, {'D', "11110100011000110001100011000111110"},
    {'E', "11111100001000011110100001000011111"}, {'F', "11111100001000011110100001000010000"},
    {'G', "01110100011000010111100011000101111"}, {'H', "10001100011000111111100011000110001"},
    {'I', "01110001000010000100001000010001110"}, {'J', "00111000100001000010000101001001100"},
    {'K', "10001100101010011000101001001010001"}, {'L', "10000100001000010000100001000011111"},
    {'M', "10001110111010110101100011000110001"}, {'N', "10001110011010110011100011000110001"},
    {'O', "01110100011000110001100011000101110"}, {'P', "11110100011000111110100001000010000"},
    {'Q', "01110100011000110001101011001001101"}, {'R', "11110100011000111110101001001010001"},
    {'S', "01111100001000001110000010000111110"}, {'T', "11111001000010000100001000010000100"},
    {'U', "10001100011000110001100011000101110"}, {'V', "10001100011000110001100010101000100"},
    {'W', "10001100011000110101101011010101010"}, {'X', "10001100010101000100010101000110001"},
    {'Y', "10001100010101000100001000010000100"}, {'Z', "11111000010001000100010001000011111"},
    {'$', "00100011111010001110001011111000100"}, {':', "00000011000110000000011000110000000"},
    {'.', "00000000000000000000000000110001100"}, {',', "00000000000000000000011000010001000"},
    {'-', "00000000000000011111000000000000000"}, {'=', "00000000001111100000111110000000000"},
    {'/', "00001000100001000100010000100010000"}, {'(', "00010001000100001000010000010000010"},
    {')', "01000001000001000010000100010001000"}, {'[', "01110010000100001000010000100001110"},
    {']', "01110000100001000010000100001001110"}, {'#', "01010010101111101010111110101001010"},
    {'+', "00000001000010011111001000010000000"}, {'>', "01000001000001000001000100010001000"},
    {'<', "00010001000100010000010000010000010"}, {'?', "01110100010000100010001000000000100"},
    {'_', "00000000000000000000000000000011111"}, {'*', "00000101010111011111011101010100000"},
    {'!', "00100001000010000100001000000000100"}, {'%', "11001110100001000100010000101110011"},
    {'\'', "00100001000100000000000000000000000"},
};
const char *glyphRows(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    for (const Glyph &g : glyphs) {
        if (g.c == c) return g.rows;
    }
    return nullptr;
}
} // namespace

Image::Image(int w, int h) : width(w), height(h), rgba(static_cast<std::size_t>(w * h * 4), 0) {
    for (std::size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
}

void Image::put(int x, int y, const ScreenFrames::Pixel &c) {
    if (x < 0 || y < 0 || x >= width || y >= height) return;
    const auto offset = static_cast<std::size_t>((y * width + x) * 4);
    for (int i = 0; i < 4; ++i) rgba[offset + static_cast<std::size_t>(i)] = c[static_cast<std::size_t>(i)];
}

void Image::fill(int x, int y, int w, int h, const ScreenFrames::Pixel &c) {
    for (int row = y; row < y + h; ++row) {
        for (int column = x; column < x + w; ++column) put(column, row, c);
    }
}

void drawText(Image &image, int x, int y, std::string_view text, const ScreenFrames::Pixel &c, int scale) {
    int cx = x;
    for (char ch : text) {
        if (ch == '\n') {
            cx = x;
            y += 8 * scale;
            continue;
        }
        if (ch != ' ') {
            const char *rows = glyphRows(ch);
            if (!rows) rows = glyphRows('?');
            for (int row = 0; row < 7; ++row) {
                for (int column = 0; column < 5; ++column) {
                    if (rows[row * 5 + column] == '1') image.fill(cx + column * scale, y + row * scale, scale, scale, c);
                }
            }
        }
        cx += 6 * scale;
    }
}

Image patternTables(const NesPpu &ppu, uint8_t palette) {
    Image image(256, 128);
    const uint16_t paletteBase = static_cast<uint16_t>(0x3f00u + (palette & 7u) * 4u);
    for (unsigned table = 0; table < 2; ++table) {
        for (unsigned tile = 0; tile < 256; ++tile) {
            const auto base = static_cast<uint16_t>(table * 0x1000u + tile * 16u);
            for (unsigned row = 0; row < 8; ++row) {
                const uint8_t low = ppu.peekVram(static_cast<uint16_t>(base + row));
                const uint8_t high = ppu.peekVram(static_cast<uint16_t>(base + row + 8u));
                for (unsigned column = 0; column < 8; ++column) {
                    const unsigned bit = 7u - column;
                    const unsigned value = (((high >> bit) & 1u) << 1) | ((low >> bit) & 1u);
                    const uint8_t index = ppu.peekVram(value == 0 ? 0x3f00 : static_cast<uint16_t>(paletteBase + value));
                    image.put(static_cast<int>(table * 128u + (tile % 16u) * 8u + column),
                              static_cast<int>((tile / 16u) * 8u + row), colour(index));
                }
            }
        }
    }
    return image;
}

Image nametables(const NesPpu &ppu) {
    Image image(512, 480);
    const uint16_t patternBase = (ppu.control() & 0x10u) ? 0x1000u : 0x0000u;
    for (unsigned table = 0; table < 4; ++table) {
        const auto base = static_cast<uint16_t>(0x2000u + table * 0x400u);
        const int originX = static_cast<int>((table & 1u) * 256u), originY = static_cast<int>((table >> 1) * 240u);
        for (unsigned cell = 0; cell < 960; ++cell) {
            const unsigned tx = cell % 32u, ty = cell / 32u;
            const uint8_t tile = ppu.peekVram(static_cast<uint16_t>(base + cell));
            const uint8_t attribute = ppu.peekVram(static_cast<uint16_t>(base + 0x3c0u + (ty / 4u) * 8u + tx / 4u));
            const unsigned shift = ((ty & 2u) << 1) | (tx & 2u);
            const unsigned palette = (attribute >> shift) & 3u;
            for (unsigned row = 0; row < 8; ++row) {
                const auto address = static_cast<uint16_t>(patternBase + tile * 16u + row);
                const uint8_t low = ppu.peekVram(address), high = ppu.peekVram(static_cast<uint16_t>(address + 8u));
                for (unsigned column = 0; column < 8; ++column) {
                    const unsigned bit = 7u - column;
                    const unsigned value = (((high >> bit) & 1u) << 1) | ((low >> bit) & 1u);
                    const uint8_t index =
                        ppu.peekVram(value == 0 ? 0x3f00 : static_cast<uint16_t>(0x3f00u + palette * 4u + value));
                    image.put(originX + static_cast<int>(tx * 8u + column), originY + static_cast<int>(ty * 8u + row),
                              colour(index));
                }
            }
        }
    }
    // Scroll window: 256x240 from t (coarse/fine Y, nametable bits) and fine X.
    const uint16_t t = ppu.scroll().t;
    const int sx = static_cast<int>(((t & 0x1fu) * 8u + ppu.scroll().x) + ((t & 0x400u) ? 256u : 0u));
    const int sy = static_cast<int>((((t >> 5) & 0x1fu) * 8u + ((t >> 12) & 7u)) + ((t & 0x800u) ? 240u : 0u));
    const ScreenFrames::Pixel frame{255, 40, 40, 255};
    for (int i = 0; i < 256; ++i) {
        image.put((sx + i) % 512, sy % 480, frame);
        image.put((sx + i) % 512, (sy + 239) % 480, frame);
    }
    for (int i = 0; i < 240; ++i) {
        image.put(sx % 512, (sy + i) % 480, frame);
        image.put((sx + 255) % 512, (sy + i) % 480, frame);
    }
    return image;
}

Image paletteSwatches(const NesPpu &ppu, int cell) {
    Image image(16 * cell, 2 * cell);
    for (unsigned i = 0; i < 32; ++i) {
        image.fill(static_cast<int>(i % 16u) * cell, static_cast<int>(i / 16u) * cell, cell, cell,
                   colour(ppu.peekVram(static_cast<uint16_t>(0x3f00u + i))));
    }
    return image;
}

std::string cpuText(const Machine &machine) {
    const auto &cpu = machine.cpu();
    const uint8_t p = cpu.status();
    std::string flags = "NV-BDIZC";
    for (int bit = 0; bit < 8; ++bit) {
        if (!((p >> (7 - bit)) & 1u)) flags[static_cast<std::size_t>(bit)] = '.';
    }
    std::ostringstream out;
    out << "PC:$" << hex(cpu.PC(), 4) << " A:$" << hex(cpu.A(), 2) << " X:$" << hex(cpu.X(), 2) << " Y:$"
        << hex(cpu.Y(), 2) << "\nP:$" << hex(p, 2) << ' ' << flags << " SP:$" << hex(cpu.stack(), 2)
        << "\nCYC:" << machine.clocks().cpuCycles << " PICTURE:" << machine.ppuClock().frameNumber()
        << (machine.instructionTrace() ? "" : " (mid-instruction)");
    return out.str();
}

std::string ppuText(const NesPpu &ppu) {
    const auto &s = ppu.scroll();
    std::ostringstream out;
    out << "CTRL:$" << hex(ppu.control(), 2) << " MASK:$" << hex(ppu.mask(), 2) << " STATUS:$" << hex(ppu.status(), 2)
        << "\nV:$" << hex(s.v, 4) << " T:$" << hex(s.t, 4) << " X:" << static_cast<unsigned>(s.x)
        << " W:" << (s.w ? 1 : 0) << "\nLINE:" << ppu.scanline() << " DOT:" << ppu.dot()
        << " OAMADDR:$" << hex(ppu.oamAddress(), 2);
    return out.str();
}

std::string oamText(const NesPpu &ppu) {
    std::ostringstream out;
    const auto &oam = ppu.oam();
    for (unsigned i = 0; i < 64; ++i) {
        out << hex(i, 2) << ": Y" << hex(oam[i * 4u], 2) << " T" << hex(oam[i * 4u + 1u], 2) << " A"
            << hex(oam[i * 4u + 2u], 2) << " X" << hex(oam[i * 4u + 3u], 2) << '\n';
    }
    return out.str();
}

std::string mapperText(const Machine &machine) {
    std::string text = machine.cartridge().describeMapper();
    if (machine.cartridge().irqPending()) text += " (IRQ line high)";
    return text;
}

std::string apuText(const Machine &machine) {
    const auto *apu = dynamic_cast<const Apu2A03 *>(&machine.apuClock());
    if (!apu) return "APU: not the 2A03 model";
    std::ostringstream out;
    for (unsigned i = 0; i < 2; ++i) {
        out << "PULSE" << i + 1 << ": OUT " << static_cast<unsigned>(apu->pulseOutput(i)) << " LEN "
            << static_cast<unsigned>(apu->pulseLength(i)) << " PERIOD $" << hex(apu->pulsePeriod(i), 3) << '\n';
    }
    out << "TRIANGLE: OUT " << static_cast<unsigned>(apu->triangleOutput()) << " LEN "
        << static_cast<unsigned>(apu->triangleLength()) << " LINEAR " << static_cast<unsigned>(apu->triangleLinear())
        << "\nNOISE: OUT " << static_cast<unsigned>(apu->noiseOutput()) << " LEN "
        << static_cast<unsigned>(apu->noiseLength()) << "\nDMC: OUT " << static_cast<unsigned>(apu->dmcOutput())
        << "\nIRQ: FRAME " << (apu->frameIrqFlag() ? 1 : 0) << " DMC " << (apu->dmcIrqFlag() ? 1 : 0);
    return out.str();
}

Ram readRam(const Machine &machine) {
    Ram ram{};
    for (uint16_t i = 0; i < ram.size(); ++i) ram[i] = machine.peek(i).value_or(0);
    return ram;
}

std::string ramText(const Ram &now, const Ram *previous, uint16_t start, uint16_t length) {
    std::ostringstream out;
    const unsigned end = std::min<unsigned>(2048u, static_cast<unsigned>(start) + length);
    for (unsigned row = start & ~15u; row < end; row += 16) {
        out << hex(row, 4) << ':';
        for (unsigned i = row; i < row + 16 && i < end; ++i) {
            const bool changed = previous && (*previous)[i] != now[i];
            out << (changed ? '[' : ' ') << hex(now[i], 2) << (changed ? ']' : ' ');
        }
        out << '\n';
    }
    return out.str();
}

void RamSearch::start(const Ram &ram) {
    _started = true;
    _previous = ram;
    _candidates.resize(ram.size());
    for (uint16_t i = 0; i < ram.size(); ++i) _candidates[i] = i;
}

void RamSearch::filter(const Ram &ram, Filter f, uint8_t value) {
    if (!_started) start(ram);
    std::vector<uint16_t> kept;
    for (uint16_t address : _candidates) {
        const uint8_t before = _previous[address], now = ram[address];
        bool keep = false;
        switch (f) {
        case Filter::Changed: keep = now != before; break;
        case Filter::Unchanged: keep = now == before; break;
        case Filter::Increased: keep = now > before; break;
        case Filter::Decreased: keep = now < before; break;
        case Filter::Equals: keep = now == value; break;
        }
        if (keep) kept.push_back(address);
    }
    _candidates = std::move(kept);
    _previous = ram;
}

void RamSearch::apply(Machine &machine) const {
    for (const auto &[address, value] : _locks) machine.pokeRam(address, value);
}

std::optional<RamSearch::Filter> parseFilter(std::string_view name) {
    if (name == "changed") return RamSearch::Filter::Changed;
    if (name == "unchanged") return RamSearch::Filter::Unchanged;
    if (name == "increased") return RamSearch::Filter::Increased;
    if (name == "decreased") return RamSearch::Filter::Decreased;
    if (name == "equals") return RamSearch::Filter::Equals;
    return std::nullopt;
}
} // namespace matnes::debugview
