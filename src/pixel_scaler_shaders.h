#pragma once

// GLSL ES 1.00 versions of mmpx2x and xbr2x (pixel_scaler.cpp) for
// ScreenRenderer: drawn once per new picture into a 512x480 texture, one
// fragment per output pixel. They follow the CPU code rule by rule and give
// the same pixels (checked by --screen-snapshot, see screen_renderer.h).
//
// Each fragment finds its source pixel p and its quarter `sub` (x: 0 left,
// 1 right; y: 0 top, 1 bottom) from gl_FragCoord. Texture row 0 is the top
// picture row in both textures, so "up" is y - 1. The source texture uses
// NEAREST and CLAMP_TO_EDGE: reads outside the picture give the edge pixel,
// as the CPU code's clamping does. Colours are compared exactly (the same
// RGBA8 texel always gives the same float); lumas and distances are computed
// as exact integers in floats, which needs highp (available on the Pi's V3D
// and VideoCore IV, and in WebGL on practically all devices).

namespace matnes::shaders {

constexpr auto scalerHeader = R"(#version 100
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
uniform sampler2D source;
uniform vec2 sourceSize;
vec2 p;   // Source pixel of this fragment.
vec2 sub; // Quarter of the source pixel: (0|1, 0|1).
vec3 at(float dx, float dy) { return texture2D(source, (p + vec2(dx, dy) + 0.5) / sourceSize).rgb; }
vec3 channels255(vec3 c) { return floor(c * 255.0 + 0.5); }
void locate() {
    vec2 target = floor(gl_FragCoord.xy);
    p = floor(target * 0.5);
    sub = target - 2.0 * p;
}
)";

// MMPX: all four quarters J K / L M are worked out (the 2:1 slope rules copy
// between them), then the fragment keeps its own.
constexpr auto mmpxSource = R"(
float luma(vec3 c) { return dot(channels255(c), vec3(1.0)); }
bool allEq2(vec3 b, vec3 a0, vec3 a1) { return b == a0 && b == a1; }
bool allEq3(vec3 b, vec3 a0, vec3 a1, vec3 a2) { return b == a0 && b == a1 && b == a2; }
bool allEq4(vec3 b, vec3 a0, vec3 a1, vec3 a2, vec3 a3) { return b == a0 && b == a1 && b == a2 && b == a3; }
bool anyEq3(vec3 b, vec3 a0, vec3 a1, vec3 a2) { return b == a0 || b == a1 || b == a2; }
bool noneEq2(vec3 b, vec3 a0, vec3 a1) { return b != a0 && b != a1; }
bool noneEq4(vec3 b, vec3 a0, vec3 a1, vec3 a2, vec3 a3) { return b != a0 && b != a1 && b != a2 && b != a3; }

void main() {
    locate();
    vec3 A = at(-1.0, -1.0), B = at(0.0, -1.0), C = at(1.0, -1.0);
    vec3 D = at(-1.0, 0.0), E = at(0.0, 0.0), F = at(1.0, 0.0);
    vec3 G = at(-1.0, 1.0), H = at(0.0, 1.0), I = at(1.0, 1.0);
    if (allEq4(E, A, B, C, D) && allEq4(E, F, G, H, I)) { // Flat area: nothing to round.
        gl_FragColor = vec4(E, 1.0);
        return;
    }
    vec3 J = E, K = E, L = E, M = E;
    vec3 P = at(0.0, -2.0), Q = at(-2.0, 0.0), R = at(2.0, 0.0), S = at(0.0, 2.0);
    float Bl = luma(B), Dl = luma(D), El = luma(E), Fl = luma(F), Hl = luma(H);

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
    if ((E != F && allEq4(E, C, I, D, Q) && allEq2(F, B, H)) && (F != at(3.0, 0.0))) { K = F; M = F; }
    if ((E != D && allEq4(E, A, G, F, R) && allEq2(D, B, H)) && (D != at(-3.0, 0.0))) { J = D; L = D; }
    if ((E != H && allEq4(E, G, I, B, P) && allEq2(H, D, F)) && (H != at(0.0, 3.0))) { L = H; M = H; }
    if ((E != B && allEq4(E, A, C, H, S) && allEq2(B, D, F)) && (B != at(0.0, -3.0))) { J = B; K = B; }
    if (Bl < El && allEq4(E, G, H, I, S) && noneEq4(E, A, D, C, F)) { J = B; K = B; }
    if (Hl < El && allEq4(E, A, B, C, P) && noneEq4(E, D, G, I, F)) { L = H; M = H; }
    if (Fl < El && allEq4(E, A, D, G, Q) && noneEq4(E, B, C, I, H)) { K = F; M = F; }
    if (Dl < El && allEq4(E, C, F, I, R) && noneEq4(E, B, A, G, H)) { J = D; L = D; }

    // 2:1 slopes.
    if (H != B) {
        if (H != A && H != E && H != C) {
            if (allEq3(H, G, F, R) && noneEq2(H, D, at(2.0, -1.0))) L = M;
            if (allEq3(H, I, D, Q) && noneEq2(H, F, at(-2.0, -1.0))) M = L;
        }
        if (B != I && B != G && B != E) {
            if (allEq3(B, A, F, R) && noneEq2(B, D, at(2.0, 1.0))) J = K;
            if (allEq3(B, C, D, Q) && noneEq2(B, F, at(-2.0, 1.0))) K = J;
        }
    }
    if (F != D) {
        if (D != I && D != E && D != C) {
            if (allEq3(D, A, H, S) && noneEq2(D, B, at(1.0, 2.0))) J = L;
            if (allEq3(D, G, B, P) && noneEq2(D, H, at(1.0, -2.0))) L = J;
        }
        if (F != E && F != A && F != G) {
            if (allEq3(F, C, H, S) && noneEq2(F, B, at(-1.0, 2.0))) K = M;
            if (allEq3(F, I, B, P) && noneEq2(F, H, at(-1.0, -2.0))) M = K;
        }
    }
    vec3 top = sub.x < 0.5 ? J : K;
    vec3 bottom = sub.x < 0.5 ? L : M;
    gl_FragColor = vec4(sub.y < 0.5 ? top : bottom, 1.0);
}
)";

// 2xBR: only this fragment's corner of E, mirrored by `dir` (the CPU code's
// sx, sy), so at(dx, dy) below is the CPU code's at(dx, dy).
constexpr auto xbrSource = R"(
vec2 dir;
vec3 mirrored(float dx, float dy) { return at(dir.x * dx, dir.y * dy); }
// C++ integer division (rounds towards zero) of an exact integer by 1000.
float divide1000(float x) { return sign(x) * floor((abs(x) + 0.5) / 1000.0); }
vec3 yuv(vec3 c) {
    vec3 n = channels255(c);
    return vec3(divide1000(dot(n, vec3(299.0, 587.0, 114.0))), divide1000(dot(n, vec3(-169.0, -331.0, 500.0))),
                divide1000(dot(n, vec3(500.0, -419.0, -81.0))));
}
float d(vec3 a, vec3 b) { return dot(abs(a - b), vec3(48.0, 7.0, 6.0)); }

void main() {
    locate();
    dir = sub * 2.0 - 1.0;
    vec3 E = at(0.0, 0.0), F = mirrored(1.0, 0.0), H = mirrored(0.0, 1.0);
    if (F == E && H == E) { // No edge can cross this corner.
        gl_FragColor = vec4(E, 1.0);
        return;
    }
    vec3 e = yuv(E), f = yuv(F), h = yuv(H);
    vec3 i = yuv(mirrored(1.0, 1.0)), c = yuv(mirrored(1.0, -1.0)), g = yuv(mirrored(-1.0, 1.0));
    vec3 dd = yuv(mirrored(-1.0, 0.0)), b = yuv(mirrored(0.0, -1.0));
    vec3 f4 = yuv(mirrored(2.0, 0.0)), h5 = yuv(mirrored(0.0, 2.0));
    vec3 i4 = yuv(mirrored(2.0, 1.0)), i5 = yuv(mirrored(1.0, 2.0));
    float alongEi = d(e, c) + d(e, g) + d(i, f4) + d(i, h5) + 4.0 * d(h, f);
    float alongFh = d(h, dd) + d(h, i5) + d(f, i4) + d(f, b) + 4.0 * d(e, i);
    vec3 colour = E;
    if (alongEi < alongFh) {
        vec3 nearer = d(e, f) <= d(e, h) ? F : H;
        colour = floor((channels255(E) + channels255(nearer)) * 0.5) / 255.0; // As mix(): halves rounded down.
    }
    gl_FragColor = vec4(colour, 1.0);
}
)";

} // namespace matnes::shaders
