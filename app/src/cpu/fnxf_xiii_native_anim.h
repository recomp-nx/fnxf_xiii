// fnxf_xiii (2027-01-01, from FNXF XIII-2): two functions of the animation as native code, step for step the game's (the same operations on the same values, so the same
// bits: _claude/anim_0101 compares them), without the way over the stack between the processor's units, the changes of its floating-point mode and
// the registers saved around them.
//   UnpackRotation  sub_8292BA60: a key's 43 bits (17 for w, 22 for the direction, 4 signs) as a quaternion
//   Slerp           sub_82295FE8: between two quaternions (with sub_82295820, the arc cosine, and sub_82295750, the sine)
#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace fnxf_xiii::native_anim {

using V = simde__m128;
inline V Bits(uint32_t v) { return simde_mm_castsi128_ps(simde_mm_set1_epi32(int(v))); }
inline V Mul(V a, V b) { return simde_mm_mul_ps(a, b); }
inline V Madd(V a, V b, V c) { return rex::ppc::vmx_madd_ps(a, b, c); }
inline V Nmsub(V a, V b, V c) { return rex::ppc::vmx_nmsub_ps(a, b, c); }
inline V Xor(V a, V b) { return simde_mm_xor_ps(a, b); }
inline V Load(const uint8_t *base, uint32_t ea) {
  return simde_mm_castsi128_ps(REX_BSWAP128(simde_mm_load_si128(reinterpret_cast<const simde__m128i *>(REX_RAW_ADDR(ea & ~15u)))));
}
inline void Store(uint8_t *base, uint32_t ea, V v) {
  ea &= ~15u;
  REX_CARD(ea);
  simde_mm_store_si128(reinterpret_cast<simde__m128i *>(REX_RAW_ADDR(ea)), REX_BSWAP128(simde_mm_castps_si128(v)));
}
inline V Words(float x, float y, float z, float w) { return simde_mm_set_ps(x, y, z, w); }  // the guest's first word is the last lane
inline float F(uint32_t v) { return std::bit_cast<float>(v); }

// r3 where to, r4 the key, r5 (a byte) whether w is kept as its distance from 1.
inline void UnpackRotation(PPCContext &ctx, uint8_t *base) {
  const uint64_t q = uint64_t(int64_t(REX_LOAD_U64(ctx.r4.u32)) >> 16);
  ctx.fpscr.disableFlushMode();  // (nothing here becomes small enough for the mode to matter)
  float w = float(int32_t(q & 0x1FFFF)) * F(0x37000040u);
  if (ctx.r5.u32 & 0xFF) w = float(rex::ppc::fnmsub(double(w), double(w), 1.0));
  const int32_t n = int32_t(q >> 17 & 0x3FFFFF), k = int32_t(std::sqrt(float(n)));
  const float half_pi = F(0x3FC90FDBu);
  const float up = float(rex::ppc::fnmsub(double(k), double(F(0x3A001002u)), 1.0)) * half_pi;
  const float around = k ? float(n - k * k) / float(2 * k) * half_pi : 0.0f;
  const float across = std::sqrt(float(rex::ppc::fnmsub(double(w), double(w), 1.0)));
  // the four sines
  const V x = Words(-around, half_pi - around, up, up - half_pi);
  const V x2 = Mul(x, x), x3 = Mul(x, x2), x5 = Mul(x2, x3), x7 = Mul(x2, x5), x9 = Mul(x2, x7);
  V s = Madd(x3, Bits(0xBE2AAAA4u), x);
  s = Madd(x5, Bits(0x3C08873Eu), s);
  s = Madd(x7, Bits(0xB94FB21Fu), s);
  s = Madd(x9, Bits(0x362E9C14u), s);
  const float s3 = simde_mm_cvtss_f32(s);
  V v = Mul(simde_mm_shuffle_ps(s, s, SIMDE_MM_SHUFFLE(2, 1, 3, 0)), Words(-s3, 1.0f, s3, 0.0f));
  v = Mul(v, simde_mm_set1_ps(across));
  // the signs: bit 42 w's, 41 to 39 those of x, y and z against it
  alignas(16) static constexpr uint32_t kSigns[8][4] = {
#define FNXF_SIGNS(x, y, z) {0, z * 0x80000000u, y * 0x80000000u, x * 0x80000000u}
      FNXF_SIGNS(0, 0, 0), FNXF_SIGNS(0, 0, 1), FNXF_SIGNS(0, 1, 0), FNXF_SIGNS(0, 1, 1),
      FNXF_SIGNS(1, 0, 0), FNXF_SIGNS(1, 0, 1), FNXF_SIGNS(1, 1, 0), FNXF_SIGNS(1, 1, 1)};
#undef FNXF_SIGNS
  const bool negative = q >> 42 & 1;
  v = Xor(v, simde_mm_load_ps(reinterpret_cast<const float *>(kSigns[(q >> 39 & 7) ^ (negative ? 7 : 0)])));
  Store(base, ctx.r3.u32, simde_mm_move_ss(v, simde_mm_set_ss(negative ? -w : w)));
}

// The arc cosine of a value from 0 to 1 (sub_82295820).
inline V ArcCosine(V x) {
  const V a = simde_mm_andnot_ps(Bits(0x80000000u), x), half = Bits(0x3F000000u);
  const V a3 = Mul(Mul(x, x), a), left = simde_mm_sub_ps(Bits(0x3F800001u), a);
  const auto part = [&](uint32_t c2, uint32_t c1, uint32_t c0) { return Madd(Madd(Bits(c2), a, Bits(c1)), a, Bits(c0)); };
  const V near = Madd(part(0x3E663246u, 0xBF983F2Fu, 0x3FB58485u), a3, part(0x400B1889u, 0xC0D1360Eu, 0x40AF6AD8u));
  const V far = Madd(part(0xBD6DD42Du, 0x3F1DD7B6u, 0xBFAF4418u), a3, part(0xBED65553u, 0x408980BDu, 0xC08F6AD9u));
  V root = rex::ppc::vmx_rsqrte_ps(left);
  root = Madd(root, Nmsub(Mul(left, half), Mul(root, root), half), root);
  return simde_mm_sub_ps(Mul(Bits(0x40490FDBu), half), Madd(Mul(Nmsub(a, x, x), far), root, Mul(x, near)));
}
// The sines of four values (sub_82295750).
inline V Sine(V x) {
  static constexpr uint32_t kTerms[11] = {0xBE2AAAABu, 0x3C088889u, 0xB9500D01u, 0x3638EF1Du, 0xB2D7322Bu, 0x2F309231u,
                                          0xAB573F9Fu, 0x274A963Cu, 0xA317A4DAu, 0x1EB8DC78u, 0x9A3B0DA1u};
  const V turns = simde_mm_round_ps(Mul(x, Bits(0x3E22F983u)), SIMDE_MM_FROUND_TO_NEAREST_INT | SIMDE_MM_FROUND_NO_EXC);
  const V r = Nmsub(Bits(0x40C90FDBu), turns, x), r2 = Mul(r, r);
  V power = Mul(r2, r), sum = r;
  for (uint32_t k = 0; k < 11; ++k) {
    sum = Madd(Bits(kTerms[k]), power, sum);
    if (k < 10) power = Mul(power, r2);
  }
  return sum;
}

// r3 where to (and the result), r4, r5 the two, f1 how far from the first to the second.
inline void Slerp(PPCContext &ctx, uint8_t *base) {
  ctx.fpscr.enableFlushMode();
  const float t = float(ctx.f1.f64);
  V a = Load(base, ctx.r4.u32);
  const V b = Load(base, ctx.r5.u32), one = Bits(0x3F800000u), to = simde_mm_set1_ps(t), from = simde_mm_sub_ps(one, to);
  V dot = rex::ppc::vmx_dot4_ps(a, b);  // (all lanes)
  if (simde_mm_cvtss_f32(dot) < 0.0f) {  // the shorter way round
    a = Xor(a, Bits(0x80000000u));
    dot = Xor(dot, Bits(0x80000000u));
  }
  V of_a = from, of_b = to;
  if (F(REX_LOAD_U32(0x8201'1684u)) > simde_mm_cvtss_f32(dot)) {  // (nearly the same: a straight line)
    const V angle = ArcCosine(dot);
    const V sines = Sine(Mul(simde_mm_unpackhi_ps(from, simde_mm_unpackhi_ps(to, one)), angle));  // of 1, 1 - t, t, 1 - t times the angle
    const V sine = simde_mm_shuffle_ps(sines, sines, SIMDE_MM_SHUFFLE(3, 3, 3, 3));
    const V estimate = Bits(rex::ppc::hw_est::EstimateReciprocal(std::bit_cast<uint32_t>(simde_mm_cvtss_f32(sine))));
    V inverse = Madd(estimate, Nmsub(sine, estimate, one), estimate);
    const float once = simde_mm_cvtss_f32(inverse);
    inverse = once == once ? Madd(inverse, Nmsub(sine, inverse, one), inverse) : estimate;
    const V parts = Mul(sines, inverse);
    of_a = simde_mm_shuffle_ps(parts, parts, SIMDE_MM_SHUFFLE(2, 2, 2, 2));
    of_b = simde_mm_shuffle_ps(parts, parts, SIMDE_MM_SHUFFLE(1, 1, 1, 1));
  }
  const V result = Madd(a, of_a, Mul(b, of_b));
  Store(base, ctx.r3.u32, result);
  simde_mm_store_ps(ctx.v0.f32, result);
}

}  // namespace fnxf_xiii::native_anim
