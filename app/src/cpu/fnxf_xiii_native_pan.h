// fnxf_xiii (2026-12-21): fnxf_xiii_lr's native of 2026-12-06 for FF XIII. FF XIII's sub_829C09C0 is an older build of LR's
// sub_82D7BEB8 (other registers, a 272-byte frame whose gain and delta copies sit at the same place under the caller's
// r1, the zeroed deltas through memset, sub_82971500): the same operations in the same order. Proven against FF XIII's
// generated code under qemu-aarch64: _claude/native_audio/test_pan.cpp. The text below is LR's with FF XIII's
// addresses; its profile figures are LR's.
// fnxf_xiii_lr (2026-12-06, here for FF XIII): the game's sub_829C09C0 in native code (fnxf_xiii_native_pan). Its audio engine
// thread's second hottest function at the save (about 2 % of a core): one mono source mixed into six interleaved output
// channels (24 bytes a frame), each channel's gain stepping by its own delta every frame, the products stored or added
// to what is in the output. The descriptor (r3): +0 the source, +4 the output, +8 the six gains, +12 the six deltas (0:
// none), +20 frames, +32 add to the output (not 0) or store.
//
// The game's VMX code keeps the gains of two frames in three vectors (g0: frame n's 0-3, g13: its 4-5 and frame n+1's
// 0-1, g12: frame n+1's 2-5), runs single frames until the output is 16-byte aligned, then four frames a pass (the
// gains stepped by twice the deltas, the products added with one fused multiply-add), then the last frames singly. The
// same here with NEON in the same order, lane for lane, so the same bits; what goes is the emulation around it (the
// unaligned loads through shuffle tables, the stores a word at a time, the context's registers). Shared with
// _claude/native_audio/test_pan.cpp (the proof under qemu).
#pragma once
#include <arm_neon.h>

#include <cstdint>
#include <cstring>

namespace fnxf_xiii::native_pan {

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
// four guest floats, lane i = the i-th
inline float32x4_t Load4(const uint8_t *p) { return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }
inline void Store4(uint8_t *p, float32x4_t v) { vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v))); }
inline float32x2_t Load2(const uint8_t *p) { return vreinterpret_f32_u8(vrev32_u8(vld1_u8(p))); }
inline void Store2(uint8_t *p, float32x2_t v) { vst1_u8(p, vrev32_u8(vreinterpret_u8_f32(v))); }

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
  float32x4_t g0, g13, g12, d57, d58, d61;  // the game's v0, v13, v12 and the deltas' v57, v58, v61
};

template <typename Ctx>
inline bool Decode(const Ctx &ctx, const uint8_t *base, Call &c) {
  const uint32_t s = ctx.r3.u32;
  c.stack = ctx.r1.u32;
  if (!OneView(s, 36)) return false;
  const uint8_t *hs = base + PhysOffset(s) + s;
  c.in = LoadU32(hs + 0); c.out = LoadU32(hs + 4); c.count = LoadU32(hs + 20); c.add = LoadU32(hs + 32);
  const uint32_t gp = LoadU32(hs + 8), dp = LoadU32(hs + 12);
  // the output in whole floats a frame apart that reach 16-byte alignment (the game's first loop waits for it), the
  // source in whole floats
  if ((c.out & 7) || (c.in & 3) || !OneView(gp, 24) || (dp && !OneView(dp, 24)) ||
      !OneView(c.out, uint64_t(c.count) * 24) || !OneView(c.in, uint64_t(c.count) * 4))
    return false;
  float p[6], d[6] = {}, p1[6];
  for (int i = 0; i < 6; ++i) p[i] = LoadF32(base + PhysOffset(gp) + gp + 4 * i);
  if (dp) {
    for (int i = 0; i < 6; ++i) d[i] = LoadF32(base + PhysOffset(dp) + dp + 4 * i);
    for (int i = 0; i < 6; ++i) p1[i] = float(double(p[i]) + double(d[i]));  // the game's fadds (double, then float)
  } else {
    for (int i = 0; i < 6; ++i) p1[i] = p[i];
  }
  const float g0[4] = {p[0], p[1], p[2], p[3]}, g13[4] = {p[4], p[5], p1[0], p1[1]}, g12[4] = {p1[2], p1[3], p1[4], p1[5]};
  const float d57[4] = {d[0], d[1], d[2], d[3]}, d58[4] = {d[4], d[5], d[0], d[1]}, d61[4] = {d[2], d[3], d[4], d[5]};
  c.g0 = vld1q_f32(g0); c.g13 = vld1q_f32(g13); c.g12 = vld1q_f32(g12);
  c.d57 = vld1q_f32(d57); c.d58 = vld1q_f32(d58); c.d61 = vld1q_f32(d61);
  return true;
}

inline void Run(uint8_t *base, const Call &c) {
  const uint8_t *hi = base + PhysOffset(c.in) + c.in;
  uint8_t *ho = base + PhysOffset(c.out);
  uint32_t o = c.out, n = c.count;
  float32x4_t g0 = c.g0, g13 = c.g13, g12 = c.g12;
  const bool add = c.add != 0;
  // one frame (the game's loops at 829C0B68 and from 829C0D34; the first steps g12 too)
  auto frame = [&](bool step12) {
    const float32x4_t s = vdupq_n_f32(LoadF32(hi));
    hi += 4;
    if (step12) g12 = vaddq_f32(g12, c.d61);
    float32x4_t a = vmulq_f32(s, g0);
    g0 = vaddq_f32(g0, c.d57);
    float32x2_t b = vget_low_f32(vmulq_f32(s, g13));
    g13 = vaddq_f32(g13, c.d58);
    if (add) {
      a = vaddq_f32(a, Load4(ho + o));
      b = vadd_f32(b, Load2(ho + o + 16));
    }
    Store4(ho + o, a);
    Store2(ho + o + 16, b);
    o += 24;
  };
  if (o & 0xC) {
    if (n <= 3) goto tail;
    do {
      frame(true);
      --n;
    } while (o & 0xC);
  }
  if (n > 3) {
    const float32x4_t dd12 = vaddq_f32(c.d61, c.d61), dd13 = vaddq_f32(c.d58, c.d58), dd0 = vaddq_f32(c.d57, c.d57);
    for (uint32_t k = n / 4; k; --k) {
      const float32x4_t s = Load4(hi);
      hi += 16;
      const float32x4_t s0 = vdupq_laneq_f32(s, 0), s1 = vdupq_laneq_f32(s, 1), s2 = vdupq_laneq_f32(s, 2),
                        s3 = vdupq_laneq_f32(s, 3);
      const float32x4_t s0011 = vzip1q_f32(s, s), s2233 = vzip2q_f32(s, s);
      uint8_t *p = ho + o;
      float32x4_t o0, o1, o2, o3, o4, o5;
      if (add) {
        o0 = vfmaq_f32(Load4(p), s0, g0);
        o1 = vfmaq_f32(Load4(p + 16), s0011, g13);
        o2 = vfmaq_f32(Load4(p + 32), s1, g12);
        g13 = vaddq_f32(g13, dd13); g0 = vaddq_f32(g0, dd0); g12 = vaddq_f32(g12, dd12);
        o4 = vfmaq_f32(Load4(p + 64), s2233, g13);
        o3 = vfmaq_f32(Load4(p + 48), s2, g0);
        o5 = vfmaq_f32(Load4(p + 80), s3, g12);
      } else {
        o0 = vmulq_f32(s0, g0);
        o1 = vmulq_f32(s0011, g13);
        o2 = vmulq_f32(s1, g12);
        g13 = vaddq_f32(g13, dd13); g0 = vaddq_f32(g0, dd0); g12 = vaddq_f32(g12, dd12);
        o4 = vmulq_f32(s2233, g13);
        o3 = vmulq_f32(s2, g0);
        o5 = vmulq_f32(s3, g12);
      }
      g0 = vaddq_f32(g0, dd0); g13 = vaddq_f32(g13, dd13); g12 = vaddq_f32(g12, dd12);
      Store4(p, o0); Store4(p + 16, o1); Store4(p + 32, o2); Store4(p + 48, o3); Store4(p + 64, o4); Store4(p + 80, o5);
      o += 96;
    }
    n &= 3;
  }
tail:
  for (; n; --n) frame(false);
}

// the store cards of the output, as the game's stores would; and of its copies of the gains and deltas below r1 (r1 - 176
// to r1 - 80 in FF XIII's code: stored through pointers, so the game's code marks their pages as well)
template <typename Mark>
inline void MarkWrites(const Call &c, Mark mark) {
  mark(c.stack - 176, 96);
  if (c.count) mark(c.out, c.count * 24);
}

}  // namespace fnxf_xiii::native_pan
