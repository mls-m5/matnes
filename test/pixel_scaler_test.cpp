#include "pixel_scaler.h"
#include "mls-unit-test/unittest.h"

#include <algorithm>
#include <set>
#include <vector>

namespace {
using namespace matnes;
constexpr uint32_t white = 0xffffffffu, black = 0xff000000u, red = 0xff0000ffu;

struct Picture {
    int w, h;
    std::vector<uint32_t> px;
    Picture(int width, int height, uint32_t fill) : w(width), h(height), px(static_cast<std::size_t>(width * height), fill) {}
    uint32_t &at(int x, int y) { return px[static_cast<std::size_t>(y * w + x)]; }
};

std::vector<uint32_t> scaled(PixelMode mode, const Picture &p) {
    std::vector<uint32_t> out(static_cast<std::size_t>(4 * p.w * p.h));
    scale2x(mode, p.px, p.w, p.h, out);
    return out;
}
uint32_t outAt(const std::vector<uint32_t> &out, int w, int x, int y) { return out[static_cast<std::size_t>(y * 2 * w + x)]; }

// A few 5x7 "letters" and shapes in black on white.
Picture textPattern() {
    Picture p(24, 12, white);
    const char *rows[] = {"  X    XXXX   X   X  XXX",
                          " X X   X   X   X X  X   ",
                          "X   X  XXXX     X   XXX ",
                          "XXXXX  X   X   X X     X",
                          "X   X  XXXX   X   X XXX "};
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 24; ++x)
            if (rows[y][x] == 'X') p.at(x, y + 3) = black;
    return p;
}
} // namespace

TEST_SUIT_BEGIN(PixelScaler)

TEST_CASE("Modes parse and name; sharp is plain 2x nearest") {
    EXPECT_TRUE(parsePixelMode("rounded") == PixelMode::Rounded);
    EXPECT_TRUE(parsePixelMode("smooth") == PixelMode::Smooth);
    EXPECT_TRUE(!parsePixelMode("blurry"));
    EXPECT_TRUE(std::string(pixelModeName(PixelMode::Sharp)) == "sharp");
    Picture p(3, 2, white);
    p.at(1, 0) = red;
    const auto out = scaled(PixelMode::Sharp, p);
    EXPECT_TRUE(outAt(out, 3, 2, 0) == red && outAt(out, 3, 3, 1) == red && outAt(out, 3, 4, 0) == white);
}

TEST_CASE("Flat pictures are unchanged in every mode") {
    const Picture flat(16, 16, red);
    for (const auto mode : {PixelMode::Rounded, PixelMode::Smooth}) {
        const auto out = scaled(mode, flat);
        EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](uint32_t c) { return c == red; }));
    }
}

TEST_CASE("MMPX: a one-pixel diagonal is connected, an isolated pixel stays square, no new colours") {
    Picture diagonal(12, 12, white);
    for (int i = 0; i < 12; ++i) diagonal.at(i, i) = black;
    const auto out = scaled(PixelMode::Rounded, diagonal);
    // The white pixel right of (5,5) gets its bottom-left quarter filled:
    // the staircase becomes a continuous line.
    EXPECT_TRUE(outAt(out, 12, 2 * 6, 2 * 5 + 1) == black);
    EXPECT_TRUE(outAt(out, 12, 2 * 6 + 1, 2 * 5) == white); // Its far corner stays white.
    Picture dot(9, 9, white);
    dot.at(4, 4) = black;
    const auto square = scaled(PixelMode::Rounded, dot);
    int blacks = 0;
    for (const auto c : square) blacks += c == black;
    EXPECT_EQ(blacks, 4);
    const auto text = textPattern();
    std::set<uint32_t> colours;
    for (const auto c : scaled(PixelMode::Rounded, text)) colours.insert(c);
    EXPECT_TRUE(colours == (std::set<uint32_t>{white, black}));
}

TEST_CASE("MMPX output of a symmetric shape is symmetric (rules are mirror-consistent)") {
    Picture diamond(11, 11, white);
    for (int y = 0; y < 11; ++y)
        for (int x = 0; x < 11; ++x)
            if (std::abs(x - 5) + std::abs(y - 5) <= 3) diamond.at(x, y) = black;
    const auto out = scaled(PixelMode::Rounded, diamond);
    bool symmetric = true;
    for (int y = 0; y < 22; ++y)
        for (int x = 0; x < 22; ++x) symmetric = symmetric && outAt(out, 11, x, y) == outAt(out, 11, 21 - x, y);
    EXPECT_TRUE(symmetric);
}

TEST_CASE("2xBR: diagonal edges get blended corners, flat areas and straight edges stay sharp") {
    Picture stairs(12, 12, white);
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x <= y; ++x) stairs.at(x, y) = black; // A 45-degree edge.
    const auto out = scaled(PixelMode::Smooth, stairs);
    const uint32_t grey = 0xff7f7f7fu; // 50/50 of black and white.
    int greys = 0;
    std::set<uint32_t> colours;
    for (const auto c : out) {
        greys += c == grey;
        colours.insert(c);
    }
    EXPECT_TRUE(greys > 8);
    EXPECT_TRUE(colours == (std::set<uint32_t>{white, black, grey}));
    Picture bar(10, 10, white);
    for (int x = 0; x < 10; ++x) bar.at(x, 5) = black; // Horizontal line: no blending.
    const auto barOut = scaled(PixelMode::Smooth, bar);
    EXPECT_TRUE(std::none_of(barOut.begin(), barOut.end(), [&](uint32_t c) { return c == grey; }));
}

TEST_SUIT_END
