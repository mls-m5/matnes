#include "pixel_scaler.h"

#include <array>
#include <cstdlib>
#include <stdexcept>
#include <vector>

namespace matnes {
namespace {
// Edge-clamped source access.
struct Source {
    std::span<const uint32_t> pixels;
    int width, height;
    uint32_t operator()(int x, int y) const {
        x = x < 0 ? 0 : (x >= width ? width - 1 : x);
        y = y < 0 ? 0 : (y >= height ? height - 1 : y);
        return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
    }
};

int luma(uint32_t c) { return static_cast<int>((c & 0xffu) + ((c >> 8) & 0xffu) + ((c >> 16) & 0xffu)); }

bool allEq2(uint32_t b, uint32_t a0, uint32_t a1) { return b == a0 && b == a1; }
bool allEq3(uint32_t b, uint32_t a0, uint32_t a1, uint32_t a2) { return b == a0 && b == a1 && b == a2; }
bool allEq4(uint32_t b, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    return b == a0 && b == a1 && b == a2 && b == a3;
}
bool anyEq3(uint32_t b, uint32_t a0, uint32_t a1, uint32_t a2) { return b == a0 || b == a1 || b == a2; }
bool noneEq2(uint32_t b, uint32_t a0, uint32_t a1) { return b != a0 && b != a1; }
bool noneEq4(uint32_t b, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    return b != a0 && b != a1 && b != a2 && b != a3;
}

// 50/50 mix per channel (rounding down).
uint32_t mix(uint32_t a, uint32_t b) { return ((a & 0xfefefefeu) >> 1) + ((b & 0xfefefefeu) >> 1) + (a & b & 0x01010101u); }

// Colour distance for 2xBR: weighted |dY| + |dU| + |dV| (Hyllian's YUV weights).
struct Yuv {
    int y, u, v;
};
Yuv yuv(uint32_t c) {
    const int r = static_cast<int>(c & 0xffu), g = static_cast<int>((c >> 8) & 0xffu), b = static_cast<int>((c >> 16) & 0xffu);
    return {(299 * r + 587 * g + 114 * b) / 1000, (-169 * r - 331 * g + 500 * b) / 1000, (500 * r - 419 * g - 81 * b) / 1000};
}
} // namespace

const char *pixelModeName(PixelMode mode) {
    switch (mode) {
    case PixelMode::Sharp: return "sharp";
    case PixelMode::Rounded: return "rounded";
    case PixelMode::Smooth: return "smooth";
    }
    return "sharp";
}

std::optional<PixelMode> parsePixelMode(std::string_view text) {
    if (text == "sharp") return PixelMode::Sharp;
    if (text == "rounded") return PixelMode::Rounded;
    if (text == "smooth") return PixelMode::Smooth;
    return std::nullopt;
}

// MMPX (Morgan McGuire and Mara Gagiu, "MMPX Style-Preserving Pixel Art
// Magnification", JCGT 2021): each source pixel E becomes J K / L M, taken
// from E or a neighbour by rules for 1:1 slopes, intersections and 2:1
// slopes on the 3x3 neighbourhood A..I plus P (2 up), Q (2 left), R (2
// right) and S (2 down); luma breaks ties. No new colours are created.
void mmpx2x(std::span<const uint32_t> src, int width, int height, std::span<uint32_t> dst) {
    if (src.size() < static_cast<std::size_t>(width * height) || dst.size() < static_cast<std::size_t>(4 * width * height)) {
        throw std::invalid_argument("mmpx2x: buffer too small");
    }
    const Source s{src, width, height};
    const auto out = [&](int x, int y, uint32_t j, uint32_t k, uint32_t l, uint32_t m) {
        const std::size_t row = static_cast<std::size_t>(2 * width);
        const std::size_t top = static_cast<std::size_t>(2 * y) * row + static_cast<std::size_t>(2 * x);
        dst[top] = j;
        dst[top + 1] = k;
        dst[top + row] = l;
        dst[top + row + 1] = m;
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint32_t A = s(x - 1, y - 1), B = s(x, y - 1), C = s(x + 1, y - 1);
            const uint32_t D = s(x - 1, y), E = s(x, y), F = s(x + 1, y);
            const uint32_t G = s(x - 1, y + 1), H = s(x, y + 1), I = s(x + 1, y + 1);
            uint32_t J = E, K = E, L = E, M = E;
            if (A == E && B == E && C == E && D == E && F == E && G == E && H == E && I == E) {
                out(x, y, J, K, L, M); // Flat area: nothing to round.
                continue;
            }
            const uint32_t P = s(x, y - 2), Q = s(x - 2, y), R = s(x + 2, y), S = s(x, y + 2);
            const int Bl = luma(B), Dl = luma(D), El = luma(E), Fl = luma(F), Hl = luma(H);

            // 1:1 slopes.
            if ((D == B && D != H && D != F) && (El >= Dl || E == A) && anyEq3(E, A, C, G) &&
                ((El < Dl) || A != D || E != P || E != Q))
                J = D;
            if ((B == F && B != D && B != H) && (El >= Bl || E == C) && anyEq3(E, A, C, I) &&
                ((El < Bl) || C != B || E != P || E != R))
                K = B;
            if ((H == D && H != F && H != B) && (El >= Hl || E == G) && anyEq3(E, A, G, I) &&
                ((El < Hl) || G != H || E != S || E != Q))
                L = H;
            if ((F == H && F != B && F != D) && (El >= Fl || E == I) && anyEq3(E, C, G, I) &&
                ((El < Fl) || I != H || E != R || E != S))
                M = F;

            // Intersections.
            if ((E != F && allEq4(E, C, I, D, Q) && allEq2(F, B, H)) && (F != s(x + 3, y))) K = M = F;
            if ((E != D && allEq4(E, A, G, F, R) && allEq2(D, B, H)) && (D != s(x - 3, y))) J = L = D;
            if ((E != H && allEq4(E, G, I, B, P) && allEq2(H, D, F)) && (H != s(x, y + 3))) L = M = H;
            if ((E != B && allEq4(E, A, C, H, S) && allEq2(B, D, F)) && (B != s(x, y - 3))) J = K = B;
            if (Bl < El && allEq4(E, G, H, I, S) && noneEq4(E, A, D, C, F)) J = K = B;
            if (Hl < El && allEq4(E, A, B, C, P) && noneEq4(E, D, G, I, F)) L = M = H;
            if (Fl < El && allEq4(E, A, D, G, Q) && noneEq4(E, B, C, I, H)) K = M = F;
            if (Dl < El && allEq4(E, C, F, I, R) && noneEq4(E, B, A, G, H)) J = L = D;

            // 2:1 slopes.
            if (H != B) {
                if (H != A && H != E && H != C) {
                    if (allEq3(H, G, F, R) && noneEq2(H, D, s(x + 2, y - 1))) L = M;
                    if (allEq3(H, I, D, Q) && noneEq2(H, F, s(x - 2, y - 1))) M = L;
                }
                if (B != I && B != G && B != E) {
                    if (allEq3(B, A, F, R) && noneEq2(B, D, s(x + 2, y + 1))) J = K;
                    if (allEq3(B, C, D, Q) && noneEq2(B, F, s(x - 2, y + 1))) K = J;
                }
            }
            if (F != D) {
                if (D != I && D != E && D != C) {
                    if (allEq3(D, A, H, S) && noneEq2(D, B, s(x + 1, y + 2))) J = L;
                    if (allEq3(D, G, B, P) && noneEq2(D, H, s(x + 1, y - 2))) L = J;
                }
                if (F != E && F != A && F != G) {
                    if (allEq3(F, C, H, S) && noneEq2(F, B, s(x - 1, y + 2))) K = M;
                    if (allEq3(F, I, B, P) && noneEq2(F, H, s(x - 1, y - 2))) M = K;
                }
            }
            out(x, y, J, K, L, M);
        }
    }
}

// 2xBR after Hyllian's description of the xBR family: for each output
// corner of E, compare the edge weights along the two diagonals of the 5x5
// neighbourhood; when the corner lies on an edge, blend it 50/50 towards
// the nearer of the two neighbours that share that corner. Written here
// for the bottom-right corner and mirrored (dx, dy signs) for the others.
void xbr2x(std::span<const uint32_t> src, int width, int height, std::span<uint32_t> dst) {
    if (src.size() < static_cast<std::size_t>(width * height) || dst.size() < static_cast<std::size_t>(4 * width * height)) {
        throw std::invalid_argument("xbr2x: buffer too small");
    }
    // YUV once per source pixel; distances below only subtract.
    thread_local std::vector<Yuv> yuvs;
    yuvs.resize(static_cast<std::size_t>(width * height));
    for (std::size_t i = 0; i < yuvs.size(); ++i) yuvs[i] = yuv(src[i]);
    const auto index = [&](int x, int y) {
        x = x < 0 ? 0 : (x >= width ? width - 1 : x);
        y = y < 0 ? 0 : (y >= height ? height - 1 : y);
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
    };
    const auto d = [&](std::size_t a, std::size_t b) {
        if (src[a] == src[b]) return 0;
        const Yuv &p = yuvs[a], &q = yuvs[b];
        return 48 * std::abs(p.y - q.y) + 7 * std::abs(p.u - q.u) + 6 * std::abs(p.v - q.v);
    };
    const std::size_t row = static_cast<std::size_t>(2 * width);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t e = index(x, y);
            const uint32_t E = src[e];
            std::array<uint32_t, 4> corner{E, E, E, E}; // TL, TR, BL, BR.
            for (int c = 0; c < 4; ++c) {
                const int sx = (c & 1) ? 1 : -1, sy = (c & 2) ? 1 : -1;
                const auto at = [&](int dx, int dy) { return index(x + sx * dx, y + sy * dy); };
                const std::size_t f = at(1, 0), h = at(0, 1);
                if (src[f] == E && src[h] == E) continue; // No edge can cross this corner.
                const std::size_t i5 = at(1, 1), cc = at(1, -1), g = at(-1, 1), dd = at(-1, 0), b = at(0, -1);
                const std::size_t f4 = at(2, 0), h5 = at(0, 2), i4 = at(2, 1), iy5 = at(1, 2);
                const int alongEi = d(e, cc) + d(e, g) + d(i5, f4) + d(i5, h5) + 4 * d(h, f);
                const int alongFh = d(h, dd) + d(h, iy5) + d(f, i4) + d(f, b) + 4 * d(e, i5);
                if (alongEi < alongFh) {
                    const std::size_t nearer = d(e, f) <= d(e, h) ? f : h;
                    corner[static_cast<std::size_t>(c)] = mix(E, src[nearer]);
                }
            }
            const std::size_t top = static_cast<std::size_t>(2 * y) * row + static_cast<std::size_t>(2 * x);
            dst[top] = corner[0];
            dst[top + 1] = corner[1];
            dst[top + row] = corner[2];
            dst[top + row + 1] = corner[3];
        }
    }
}

void scale2x(PixelMode mode, std::span<const uint32_t> src, int width, int height, std::span<uint32_t> dst) {
    switch (mode) {
    case PixelMode::Rounded: mmpx2x(src, width, height, dst); return;
    case PixelMode::Smooth: xbr2x(src, width, height, dst); return;
    case PixelMode::Sharp: break;
    }
    // Plain 2x (nearest), so every mode has the same output size.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint32_t p = src[static_cast<std::size_t>(y * width + x)];
            const std::size_t top = static_cast<std::size_t>(2 * y) * static_cast<std::size_t>(2 * width) + static_cast<std::size_t>(2 * x);
            dst[top] = dst[top + 1] = dst[top + 2 * static_cast<std::size_t>(width)] = dst[top + 2 * static_cast<std::size_t>(width) + 1] = p;
        }
    }
}
} // namespace matnes
