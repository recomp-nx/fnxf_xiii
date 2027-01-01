#version 460
// fnxf_xiii-dk ubo=0x6 ssbo=0x0 tex=1
// fnxf_xiii (2026-12-11): fsr1_easu_ps.glsl in packed half precision (fnxf_xiii_fsr1_half): the same inputs and
// output, EASU's taps and colour sums in halves (uam's dk_h2op), the direction analysis in f32.
// fnxf_xiii (2026-10-25, fnxf_xiii_renut_upscale_filter 3, the boot menu's "Upscaler: FSR1"): the first pass of AMD FidelityFX
// Super Resolution 1.0, EASU (edge adaptive spatial upsampling), drawn instead of the game's 1024x576 -> 1280x720 upscale
// pixel shader (render/draw.cpp kGameUpscalePs); the game's vertex shader and draw stay. FSR1's second pass, RCAS
// (sharpening), runs on the upscale's target right after this draw, before the game draws its UI (fsr1_rcas_ps.glsl,
// render/fsr1.cpp).
//
// Credits: AMD FidelityFX Super Resolution 1.0, ffx_fsr1.h (Copyright (c) 2021 Advanced Micro Devices, Inc., MIT licence;
// github.com/GPUOpen-Effects/FidelityFX-FSR). This is its 32-bit EASU path (FsrEasuF with FsrEasuSetF and FsrEasuTapF,
// FSR_EASU_F) ported to GLSL, with its approximate reciprocals (APrxLoRcpF1, APrxLoRsqF1) and the same arithmetic.
// Adapted for FNXF_XIII: fixed to 1024x576 -> 1280x720 (FsrEasuCon's constants as constants); the input position from
// the draw's texture coordinate (texcoord * size - 0.5 is FsrEasuCon's pixel * con0.xy + con0.zw), so the draw's
// viewport does not matter; the texture of fetch constant 0 from the shared constants with Renut's linear clamp sampler
// (gathers ignore the filter); alpha bilinear from the source, as the other upscalers filter it (FSR1 is colour only).
#extension GL_ARB_bindless_texture : require
#define EASU_IN_SIZE vec2(textureSize(src, 0))

// SharedConstants (render/draw.cpp): word 0 is the 2D texture of fetch constant 0 (its descriptor in bits 0-19).
layout(binding = 2, std140) uniform RenutUboShared { uvec4 v[85]; } g_UboShared;

layout(location = 0) in vec4 iTexCoord0;

// fnxf_xiii (2026-11-07, dynamic resolution; render/dynamic_resolution.h): the drawn fraction of a texture resolved from a
// dynamic-resolution target (its descriptor index bits 20-25: 0 none, n 1 - (n - 1) x SharedConstants' drs_step at
// byte 1356); 1 for the rest.
float DrsFill(uint word)
{
    const uint code = (word >> 20u) & 63u;
    return code == 0u ? 1.0 : 1.0 - float(code - 1u) * uintBitsToFloat(g_UboShared.v[84].w);
}
layout(location = 0) out vec4 oC0;

// The draw's pixel shader constants: c0.xy the source picture's size in texels (the game's upscale draw sets it).
// fnxf_xiii (2026-11-07): FsrEasuCon from the texture's size, not c0 (stale with a 1280x720 scene; any source size: 1600x900 to 1920x1080 docked too; the output's size is
// not needed, the input position comes from the texture coordinate).
layout(binding = 1, std140) uniform RenutUboPixel { vec4 v[257]; } g_UboPixel;

// fnxf_xiii (2026-12-11): packed half precision (uam's dk_h2op, ultimate base uam patch 15): one Maxwell HADD2 /
// HMUL2 / HFMA2 on two halves packed in a uint (x in the low 16 bits); ctl a constant: the kind, each operand's swizzle
// (both halves, an f32 broadcast to both lanes, x x or y y), negation, the f32 output (lane x as a float), saturation.
#define H2_ADD 0u
#define H2_MUL 1u
#define H2_FMA 2u
#define H2_F32 1u
#define H2_YY 3u
#define H2_SWA(s) ((s) << 2)
#define H2_SWB(s) ((s) << 4)
#define H2_SWC(s) ((s) << 10)
#define H2_NEGB 128u
#define H2_OUTF 16384u
#define H2_SAT 65536u
#define H2_PACK 32768u
#define FU(x) floatBitsToUint(x)
#define UF(x) uintBitsToFloat(x)
// A pair's x, its y, the two's sum, as f32.
float h2x(uint p) { return UF(dk_h2op(H2_ADD | H2_OUTF, p, 0u, 0u)); }
float h2y(uint p) { return UF(dk_h2op(H2_ADD | H2_OUTF | H2_SWA(H2_YY), p, 0u, 0u)); }
float h2sum(uint p) { return UF(dk_h2op(H2_ADD | H2_OUTF | H2_SWB(H2_YY), p, p, 0u)); }
float APrxLoRcpF1(float a) { return uintBitsToFloat(0x7ef07ebbu - floatBitsToUint(a)); }
float APrxLoRsqF1(float a) { return uintBitsToFloat(0x5f347d74u - (floatBitsToUint(a) >> 1u)); }

void main()
{
    sampler2D src = sampler2D(uvec2(g_UboShared.v[0].x & 0xFFFFFu, 0u));

    // fnxf_xiii (2026-11-07): the part drawn (dynamic resolution) is the input; the texture's size for its coordinates.
    const float fill = DrsFill(g_UboShared.v[0].x);
    const vec2 kInSize = EASU_IN_SIZE * fill;
    const vec2 inv = 1.0 / EASU_IN_SIZE;
    vec2 pp = iTexCoord0.xy * kInSize - vec2(0.5);
    vec2 fp = floor(pp);
    pp -= fp;
    // fnxf_xiii (2026-12-11): the 12 texels as packed halves, two taps a register, as AMD's FsrEasuH pairs them (the
    // arrangement of renut_nx_ultimate_base's fsr_easu_ps.deko3d.glsl, its flat test left out: every pixel is filtered).
    // Gathers around the corners: (b c) above, (i j) (f e) left, (k l) (h g) right, (n o) below (one row up from AMD's
    // p3, as the gather's x and y).
    vec2 p0 = (fp + vec2(1.0, -1.0)) * inv;
    vec2 p1 = (fp + vec2(0.0, 1.0)) * inv;
    vec2 p2 = (fp + vec2(2.0, 1.0)) * inv;
    vec2 p3 = (fp + vec2(1.0, 2.0)) * inv;
#define GH(P, C, LO, HI) uint LO = 0u, HI = 0u; { vec4 q = textureGather(src, P, C); \
    LO = dk_h2op(H2_PACK, FU(q.x), FU(q.y), 0u); HI = dk_h2op(H2_PACK, FU(q.z), FU(q.w), 0u); }
#define GH1(P, C, LO) uint LO = 0u; { vec4 q = textureGather(src, P, C); LO = dk_h2op(H2_PACK, FU(q.x), FU(q.y), 0u); }
    GH(p1, 1, ijG, feG)
    GH(p2, 1, klG, hgG)
    GH(p1, 0, ijR, feR)
    GH(p1, 2, ijB, feB)
    GH(p2, 0, klR, hgR)
    GH(p2, 2, klB, hgB)
    GH1(p0, 1, bcG)
    GH1(p3, 1, noG)
    GH1(p0, 0, bcR)
    GH1(p0, 2, bcB)
    GH1(p3, 0, noR)
    GH1(p3, 2, noB)
#undef GH
#undef GH1
    // The four nearest (f g j k): AMD's deringing range.
    const vec3 f3 = vec3(h2x(feR), h2x(feG), h2x(feB)), g3 = vec3(h2y(hgR), h2y(hgG), h2y(hgB));
    const vec3 j3 = vec3(h2y(ijR), h2y(ijG), h2y(ijB)), k3 = vec3(h2x(klR), h2x(klG), h2x(klB));
    const vec3 min4 = min(min(f3, g3), min(j3, k3));
    const vec3 max4 = max(max(f3, g3), max(j3, k3));
    // FSR's luma times 2 (0.5 r + g + 0.5 b), a pair at a time, then as f32 for the direction analysis.
#define LUMA(R, G, B) dk_h2op(H2_FMA | H2_SWB(H2_F32), dk_h2op(H2_ADD, R, B, 0u), FU(0.5), G)
    const uint bcL = LUMA(bcR, bcG, bcB), ijL = LUMA(ijR, ijG, ijB), feL = LUMA(feR, feG, feB);
    const uint klL = LUMA(klR, klG, klB), hgL = LUMA(hgR, hgG, hgB), noL = LUMA(noR, noG, noB);
#undef LUMA
    const float bL = h2x(bcL), cL = h2y(bcL), iL = h2x(ijL), jL = h2y(ijL), fL = h2x(feL), eL = h2y(feL);
    const float kL = h2x(klL), lL = h2y(klL), hL = h2x(hgL), gL = h2y(hgL), nL = h2x(noL), oL = h2y(noL);
    // AMD's FsrEasuSetF four times (S at f, T at g, U at j, V at k), the differences they share once.
    const float gf = gL - fL, fe = fL - eL, jf = jL - fL, fb = fL - bL;
    const float hg = hL - gL, kg = kL - gL, gc = gL - cL;
    const float kj = kL - jL, ji = jL - iL, nj = nL - jL;
    const float lk = lL - kL, ok = oL - kL;
    const float ix = 1.0 - pp.x, iy = 1.0 - pp.y;
    const float wS = ix * iy, wT = pp.x * iy, wU = ix * pp.y, wV = pp.x * pp.y;
    const float dXS = gL - eL, dYS = jL - bL;
    const float lXS = clamp(abs(dXS) * APrxLoRcpF1(max(abs(gf), abs(fe))), 0.0, 1.0);
    const float lYS = clamp(abs(dYS) * APrxLoRcpF1(max(abs(jf), abs(fb))), 0.0, 1.0);
    const float dXT = hL - fL, dYT = kL - cL;
    const float lXT = clamp(abs(dXT) * APrxLoRcpF1(max(abs(hg), abs(gf))), 0.0, 1.0);
    const float lYT = clamp(abs(dYT) * APrxLoRcpF1(max(abs(kg), abs(gc))), 0.0, 1.0);
    const float dXU = kL - iL, dYU = nL - fL;
    const float lXU = clamp(abs(dXU) * APrxLoRcpF1(max(abs(kj), abs(ji))), 0.0, 1.0);
    const float lYU = clamp(abs(dYU) * APrxLoRcpF1(max(abs(nj), abs(jf))), 0.0, 1.0);
    const float dXV = lL - jL, dYV = oL - gL;
    const float lXV = clamp(abs(dXV) * APrxLoRcpF1(max(abs(lk), abs(kj))), 0.0, 1.0);
    const float lYV = clamp(abs(dYV) * APrxLoRcpF1(max(abs(ok), abs(kg))), 0.0, 1.0);
    vec2 dir = vec2(dXS * wS + dXT * wT + dXU * wU + dXV * wV, dYS * wS + dYT * wT + dYU * wU + dYV * wV);
    float len = (lXS * lXS + lYS * lYS) * wS + (lXT * lXT + lYT * lYT) * wT + (lXU * lXU + lYU * lYU) * wU +
                (lXV * lXV + lYV * lYV) * wV;
    // AMD's normalisation and kernel shape.
    vec2 dir2 = dir * dir;
    float dirR = dir2.x + dir2.y;
    bool zro = dirR < (1.0 / 32768.0);
    dirR = APrxLoRsqF1(dirR);
    dirR = zro ? 1.0 : dirR;
    dir.x = zro ? 1.0 : dir.x;
    dir *= vec2(dirR);
    len = len * 0.5;
    len *= len;
    float stretch = (dir.x * dir.x + dir.y * dir.y) * APrxLoRcpF1(max(abs(dir.x), abs(dir.y)));
    vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
    // The taps. AMD: v = ((c - pp) . dir, (c - pp) x dir) * len2, d2 = min(|v|^2, 1 / lob), w = (25/16 (2/5 d2 - 1)^2
    // - 9/16) (lob d2 - 1)^2. Here v carries sqrt(lob): s = sat(|v|^2) = lob d2, u = 5/4 (2/5 d2 - 1) = K s - 5/4.
    const float q = lob * inversesqrt(lob);
    const float lx = len2.x * q, ly = len2.y * q;
    const float dxX = dir.x * lx, dyX = dir.y * lx, dxY = -dir.y * ly, dyY = dir.x * ly;
    const float K = 0.5 / lob;
    const float X0 = -(pp.x * dxX + pp.y * dyX), Y0 = -(pp.x * dxY + pp.y * dyY);
    // Two taps a pair, lane x first: v = v0 + cx dx + cy dy, cx a packed pair (halves), the pair's row cy in its f32 base.
    const float Xm = X0 - dyX, Ym = Y0 - dyY, Xp = X0 + dyX, Yp = Y0 + dyY, Xpp = Xp + dyX, Ypp = Yp + dyY;
    uint aR = 0u, aG = 0u, aB = 0u, aWp = 0u;
#define PAIR(CX, XB, YB, R, G, B) { \
    const uint vX = dk_h2op(H2_FMA | H2_SWB(H2_F32) | H2_SWC(H2_F32), CX, FU(dxX), FU(XB)); \
    const uint vY = dk_h2op(H2_FMA | H2_SWB(H2_F32) | H2_SWC(H2_F32), CX, FU(dxY), FU(YB)); \
    const uint s = dk_h2op(H2_FMA | H2_SAT, vX, vX, dk_h2op(H2_MUL, vY, vY, 0u)); \
    const uint t = dk_h2op(H2_ADD | H2_SWB(H2_F32) | H2_NEGB, s, FU(1.0), 0u); \
    const uint u = dk_h2op(H2_FMA | H2_SWB(H2_F32) | H2_SWC(H2_F32), s, FU(K), FU(-1.25)); \
    const uint wb = dk_h2op(H2_FMA | H2_SWC(H2_F32), u, u, FU(-0.5625)); \
    const uint w = dk_h2op(H2_MUL, dk_h2op(H2_MUL, wb, t, 0u), t, 0u); \
    aR = dk_h2op(H2_FMA, R, w, aR); aG = dk_h2op(H2_FMA, G, w, aG); aB = dk_h2op(H2_FMA, B, w, aB); \
    aWp = dk_h2op(H2_ADD, w, aWp, 0u); }
    PAIR(0x3C000000u, Xm, Ym, bcR, bcG, bcB)     // b (0, -1) c (1, -1)
    PAIR(0x0000BC00u, Xp, Yp, ijR, ijG, ijB)     // i (-1, 1) j (0, 1)
    PAIR(0xBC000000u, X0, Y0, feR, feG, feB)     // f (0, 0) e (-1, 0)
    PAIR(0x40003C00u, Xp, Yp, klR, klG, klB)     // k (1, 1) l (2, 1)
    PAIR(0x3C004000u, X0, Y0, hgR, hgG, hgB)     // h (2, 0) g (1, 0)
    PAIR(0x3C000000u, Xpp, Ypp, noR, noG, noB)   // n (0, 2) o (1, 2)
#undef PAIR
    const vec3 aC = vec3(h2sum(aR), h2sum(aG), h2sum(aB));
    const float aW = h2sum(aWp);
    oC0 = vec4(min(max4, max(min4, aC * vec3(1.0 / aW))), texture(src, iTexCoord0.xy * fill).a);
}
