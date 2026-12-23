// fnxf_xiii (2026-12-21): fnxf_xiii_lr's native of 2026-12-06 for FF XIII. FF XIII's sub_829C0DB0 is an older build of LR's
// sub_82D7C6C0 (other registers and stack slots, its constants loaded from the image: 2.0, 3.0, 4.0, 1.0, 0.0, the
// values LR's code uses): the same operations in the same order. One difference kept: without deltas FF XIII's code
// zeroes its deltas' copy under r1 through a pointer, which marks that stack page's card (MarkWrites does too). Proven
// against FF XIII's generated code under qemu-aarch64: _claude/native_audio/test_gain.cpp. The text below is LR's with
// FF XIII's addresses; its profile figures are LR's.
// fnxf_xiii_lr (2026-12-06, here for FF XIII): the game's sub_829C0DB0 in native code (fnxf_xiii_native_gain). Its audio engine
// thread's per-channel gain: an interleaved buffer of 1, 2 or 4 channels times each channel's gain (the diagonal of the
// mix matrix: elements 0 / 0, 3 / 0, 5, 10, 15), each gain stepping by its delta every frame, stored or added to the
// output. The descriptor (r3): +0 the input, +4 the output, +8 the gains, +12 the deltas (0: none), +20 samples, +24
// channels, +32 add (not 0) or store, +36 not 0: one channel whatever +24 says.
//
// The game's VMX code keeps four samples' gains in one vector (g: e.g. one channel's gain at samples n..n+3, or two
// channels' at two frames) and their step over four samples in another (d); single samples (until the output is 64-byte
// aligned, and the last ones) take lane 0 and rotate both vectors a lane (g's lane 0 stepped first, as fma(d, (1, 0, 0,
// 0), g) over all four lanes), sixteen samples a pass in between (fused multiply-adds when adding). The same here with
// NEON in the same order, lane for lane: the same bits. Channel counts other than 1, 2 and 4 (the game's code then
// reads its stack's leftovers as gains) are left to the game's code. Shared with _claude/native_audio/test_gain.cpp (the
// proof under qemu).
#pragma once
#include <arm_neon.h>

#include <cstdint>
#include <cstring>

namespace fnxf_xiii::native_gain {

inline uint32_t LoadU32(const uint8_t *p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}
inline float LoadF32(const uint8_t *p) {
  const uint32_t v = LoadU32(p);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
inline void StoreF32(uint8_t *p, float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  v = __builtin_bswap32(v);
  std::memcpy(p, &v, 4);
}
inline float32x4_t Load4(const uint8_t *p) { return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }
inline void Store4(uint8_t *p, float32x4_t v) { vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v))); }
// The host offset of a guest address, as the generated code's REX_PHYS_HOST_OFFSET: the 0xE0000000 view 4 KB on only on
// Windows and arm64 macOS; 0 on the Switch (an offset of 0x1000 there read and wrote 4 KB off: the XMA output at
// 0xE3F6xxxx, the audio glitches of 2026-12-06).
inline uint32_t PhysOffset(uint32_t ea) {
#if defined(_WIN32) || (defined(__APPLE__) && defined(__aarch64__))
  return ea >= 0xE0000000u ? 0x1000u : 0u;
#else
  (void)ea;
  return 0u;
#endif
}
inline bool OneView(uint32_t ea, uint64_t size) {
  if (!size) return true;
  const uint64_t end = uint64_t(ea) + size;
  if (end > 0x100000000ull) return false;
  return (ea >= 0xE0000000u) == (end - 1 >= 0xE0000000ull);
}

struct Call {
  uint32_t in, out, count, add, stack;
  bool no_deltas;
  float32x4_t g, d;
};

template <typename Ctx>
inline bool Decode(const Ctx &ctx, const uint8_t *base, Call &c) {
  const uint32_t s = ctx.r3.u32;
  c.stack = ctx.r1.u32;
  if (!OneView(s, 40)) return false;
  const uint8_t *hs = base + PhysOffset(s) + s;
  c.in = LoadU32(hs + 0); c.out = LoadU32(hs + 4); c.count = LoadU32(hs + 20); c.add = LoadU32(hs + 32);
  const uint32_t gp = LoadU32(hs + 8), dp = LoadU32(hs + 12), channels = LoadU32(hs + 24), one = LoadU32(hs + 36);
  if ((c.out & 3) || (c.in & 3) || !OneView(c.out, uint64_t(c.count) * 4) || !OneView(c.in, uint64_t(c.count) * 4) ||
      !OneView(gp, 64) || (dp && !OneView(dp, 64)))
    return false;
  auto G = [&](uint32_t i) { return LoadF32(base + PhysOffset(gp) + gp + 4 * i); };
  auto D = [&](uint32_t i) { return LoadF32(base + PhysOffset(dp) + dp + 4 * i); };
  float g[4], d[4] = {0.f, 0.f, 0.f, 0.f};
  if (one != 0 || channels == 1) {
    const float g0 = G(0);
    if (!dp) {
      g[0] = g[1] = g[2] = g[3] = g0;
    } else {
      const float d0 = D(0);
      g[0] = g0;
      g[1] = float(double(g0) + double(d0));                // fadds
      g[2] = float(__builtin_fma(double(d0), 2.0, double(g0)));  // fmadds (in double, then float)
      g[3] = float(__builtin_fma(double(d0), 3.0, double(g0)));
      d[0] = d[1] = d[2] = d[3] = float(double(d0) * 4.0);  // fmuls
    }
  } else if (channels == 2) {
    const float g0 = G(0), g3 = G(3);
    if (!dp) {
      g[0] = g0; g[1] = g3; g[2] = g0; g[3] = g3;
    } else {
      const float d0 = D(0), d3 = D(3);
      g[0] = g0; g[1] = g3;
      g[2] = float(double(d0) + double(g0));
      g[3] = float(double(g3) + double(d3));
      d[0] = d[2] = float(double(d0) * 2.0);
      d[1] = d[3] = float(double(d3) * 2.0);
    }
  } else if (channels == 4) {
    g[0] = G(0); g[1] = G(5); g[2] = G(10); g[3] = G(15);
    if (dp) { d[0] = D(0); d[1] = D(5); d[2] = D(10); d[3] = D(15); }
  } else {
    return false;
  }
  c.no_deltas = !dp;
  c.g = vld1q_f32(g);
  c.d = vld1q_f32(d);
  return true;
}

inline void Run(uint8_t *base, const Call &c) {
  const uint8_t *hi = base + PhysOffset(c.in) + c.in;
  uint8_t *ho = base + PhysOffset(c.out);
  uint32_t o = c.out, n = c.count;
  float32x4_t g = c.g, d = c.d;
  const bool add = c.add != 0;
  static const float kUnit[4] = {1.0f, 0.0f, 0.0f, 0.0f};
  const float32x4_t unit = vld1q_f32(kUnit);
  auto sample = [&]() {
    const float32x4_t next = vfmaq_f32(g, d, unit);  // vmaddfp v12, v0, v5, v13
    float r = LoadF32(hi) * vgetq_lane_f32(g, 0);
    hi += 4;
    d = vextq_f32(d, d, 1);  // vrlimi128 ..., 15, 1: a lane to the left
    g = vextq_f32(next, next, 1);
    if (add) r = r + LoadF32(ho + o);
    StoreF32(ho + o, r);
    o += 4;
  };
  if (o & 0x3C) {
    if (n <= 15) goto tail;
    do {
      sample();
      --n;
    } while (o & 0x3C);
  }
  if (n > 15) {
    for (uint32_t k = n / 16; k; --k) {
      uint8_t *p = ho + o;
      const float32x4_t i0 = Load4(hi), i1 = Load4(hi + 16), i2 = Load4(hi + 32), i3 = Load4(hi + 48);
      float32x4_t o0, o1, o2, o3;
      if (add) {
        o0 = vfmaq_f32(Load4(p), i0, g); g = vaddq_f32(g, d);
        o1 = vfmaq_f32(Load4(p + 16), i1, g); g = vaddq_f32(g, d);
        o2 = vfmaq_f32(Load4(p + 32), i2, g); g = vaddq_f32(g, d);
        o3 = vfmaq_f32(Load4(p + 48), i3, g); g = vaddq_f32(g, d);
      } else {
        const float32x4_t g1 = vaddq_f32(g, d), g2 = vaddq_f32(g1, d), g3 = vaddq_f32(g2, d);
        o0 = vmulq_f32(i0, g); o1 = vmulq_f32(i1, g1); o2 = vmulq_f32(i2, g2); o3 = vmulq_f32(i3, g3);
        g = vaddq_f32(g3, d);
      }
      Store4(p, o0); Store4(p + 16, o1); Store4(p + 32, o2); Store4(p + 48, o3);
      hi += 64;
      o += 64;
    }
    n &= 15;
  }
tail:
  for (; n; --n) sample();
}

// the store cards of the output, as the game's stores would; and, without deltas, of the stack page under r1 - 64 (the
// game's code zeroes its deltas' copy there through a pointer, so it marks that page as well)
template <typename Mark>
inline void MarkWrites(const Call &c, Mark mark) {
  if (c.no_deltas) mark(c.stack - 64, 4);
  if (c.count) mark(c.out, c.count * 4);
}

}  // namespace fnxf_xiii::native_gain
