// fnxf_xiii (2026-10-24, rewritten 2027-01-01): the two filter loops of the game's audio mixer (its thread is the largest single cost of the
// Archylte Steppe, 11 ms a frame, these two half of it) as native loops.
//
// Both are a state-variable filter (Chamberlin) over a block of samples: high = x - low - q * band, band += f * high, low += f * band; the output
// is one of them or the notch (low + high). Every sample needs the one before it. The recompiled code works in double and rounds to float after each
// operation: eight conversions in that chain, some 70 cycles a sample on the A57. Here the state stays in double for the whole call and four samples
// are made at once from the state before them: each of the four outputs and the next state is a fixed sum of the four inputs, band and low (Block:
// the sums are found by running the filter on each of the six alone). The chain is two multiply-adds for four samples. From three channels on the channels
// are worked on side by side instead (Rows), in single precision: the change of the state is computed and added, so small f keep their precision.
//
// Not the same bits: the differences are far below a sample's last bit (the test says how far). The context holds at return what the originals leave:
// r3-r12, ctr, the CA bit, cr0 and cr6, f0 and f9-f13 (to rounding). Every page written is marked after the stores ('mark').
// Test, with the exact form (bit for bit the recompiled one's) to compare with: tests/fnxf_xiii/_claude/sound_0101.
#pragma once

#include <cstdint>
#include <cstring>

#if defined(__aarch64__)
#include <arm_neon.h>

namespace fnxf_xiii::native_audio {

inline uint32_t LoadU(const uint8_t *base, uint32_t ea) {
  uint32_t u;
  std::memcpy(&u, base + ea, 4);
  return __builtin_bswap32(u);
}
inline float AsFloat(uint32_t u) {
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
inline float LoadF(const uint8_t *base, uint32_t ea) { return AsFloat(LoadU(base, ea)); }
inline void StoreF(uint8_t *base, uint32_t ea, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  u = __builtin_bswap32(u);
  std::memcpy(base + ea, &u, 4);
}
inline float Fma(float n, float m, float a) { return __builtin_fmaf(n, m, a); }

enum Mode { kLow, kBand, kHigh, kNotch };
inline Mode ModeOf(int32_t mode) { return mode == 0 ? kLow : mode == 1 ? kBand : mode == 2 ? kHigh : kNotch; }
template <Mode M, class V> inline V Output(V low, V band, V high) {
  if constexpr (M == kLow) return low;
  else if constexpr (M == kBand) return band;
  else if constexpr (M == kHigh) return high;
  else return low + high;
}
template <class F> inline void ForMode(int32_t mode, F &&f) {
  switch (ModeOf(mode)) {
  case kLow: f.template operator()<kLow>(); break;
  case kBand: f.template operator()<kBand>(); break;
  case kHigh: f.template operator()<kHigh>(); break;
  default: f.template operator()<kNotch>(); break;
  }
}

// N values (1 to 4) of a row, big-endian in memory.
template <uint32_t N> inline float32x4_t Row(const uint8_t *p) {
  uint32x4_t v = vdupq_n_u32(0);
  if constexpr (N == 4) {
    v = vld1q_u32(reinterpret_cast<const uint32_t *>(p));
  } else {
    if constexpr (N >= 2) v = vcombine_u32(vld1_u32(reinterpret_cast<const uint32_t *>(p)), vdup_n_u32(0));
    if constexpr (N & 1) v = vld1q_lane_u32(reinterpret_cast<const uint32_t *>(p + (N - 1) * 4), v, N - 1);
  }
  return vreinterpretq_f32_u8(vrev32q_u8(vreinterpretq_u8_u32(v)));
}
template <uint32_t N> inline void PutRow(uint8_t *p, float32x4_t f) {
  const uint32x4_t v = vreinterpretq_u32_u8(vrev32q_u8(vreinterpretq_u8_f32(f)));
  if constexpr (N == 4) {
    vst1q_u32(reinterpret_cast<uint32_t *>(p), v);
  } else {
    if constexpr (N >= 2) vst1_u32(reinterpret_cast<uint32_t *>(p), vget_low_u32(v));
    if constexpr (N & 1) vst1q_lane_u32(reinterpret_cast<uint32_t *>(p + (N - 1) * 4), v, N - 1);
  }
}

inline bool Apart(uint32_t a, uint64_t an, uint32_t b, uint64_t bn) {
  return uint64_t(a) + an <= b || uint64_t(b) + bn <= a;
}

// Four samples at once: the outputs and the state after them as sums over the four inputs, band and low (columns 0-3, 4, 5).
struct Block {
  float32x4_t out[6];
  float64x2_t next[6];  // {band, low}
  [[gnu::always_inline]] float32x4_t Step(float32x4_t x, float64x2_t &state) const {
    const float64x2_t x01 = vcvt_f64_f32(vget_low_f32(x)), x23 = vcvt_high_f64_f32(x);
    const float32x2_t s = vcvt_f32_f64(state);
    float32x4_t y = vmulq_laneq_f32(out[0], x, 0);
    y = vfmaq_laneq_f32(y, out[1], x, 1);
    y = vfmaq_laneq_f32(y, out[2], x, 2);
    y = vfmaq_laneq_f32(y, out[3], x, 3);
    y = vfmaq_lane_f32(y, out[4], s, 0);
    y = vfmaq_lane_f32(y, out[5], s, 1);
    float64x2_t t = vmulq_laneq_f64(next[0], x01, 0);
    t = vfmaq_laneq_f64(t, next[1], x01, 1);
    t = vfmaq_laneq_f64(t, next[2], x23, 0);
    t = vfmaq_laneq_f64(t, next[3], x23, 1);
    t = vfmaq_laneq_f64(t, next[4], state, 0);
    state = vfmaq_laneq_f64(t, next[5], state, 1);
    return y;
  }
};
template <Mode M> Block MakeBlock(double f, double q) {
  Block block;
  for (int k = 0; k < 6; ++k) {
    double band = k == 4, low = k == 5;
    float out[4];
    for (int i = 0; i < 4; ++i) {
      const double high = (i == k) - low - q * band;
      band += f * high;
      low += f * band;
      out[i] = float(Output<M>(low, band, high));
    }
    block.out[k] = vld1q_f32(out);
    block.next[k] = float64x2_t{band, low};
  }
  return block;
}

// sub_829C7260(r3 = the filter): one channel. [r3+0] input, [r3+4] output, [r3+8] low state, [r3+12] band state,
// [r3+16] samples, [r3+24] mode (0 low, 1 band, 2 high, else notch), [r3+28] f (float), [r3+32] q (float).
template <class Ctx, class Mark> void FilterMono(Ctx &ctx, uint8_t *base, Mark &&mark) {
  const uint32_t s = ctx.r3.u32;
  const float f = LoadF(base, s + 28), q = LoadF(base, s + 32);
  const uint32_t low_p = LoadU(base, s + 8), band_p = LoadU(base, s + 12), n = LoadU(base, s + 16);
  const uint32_t in = LoadU(base, s + 0), out = LoadU(base, s + 4);
  const int32_t mode = int32_t(LoadU(base, s + 24));
  double low = LoadF(base, low_p), band = LoadF(base, band_p);
  ctx.fpscr.disableFlushMode();
  ctx.r9.u64 = in;
  ctx.r10.u64 = n;
  ctx.r11.u64 = out;
  if (n != 0) {
    double high = 0, d = 0;
    const uint32_t fours = Apart(in, uint64_t(n) * 4, out, uint64_t(n) * 4) || in == out ? (n - 1) / 4 : 0;  // (the last sample by itself: the registers)
    ForMode(mode, [&]<Mode M>() {
      if (fours) {
        const Block block = MakeBlock<M>(f, q);
        float64x2_t state = {band, low};
        const uint8_t *from = base + in;
        uint8_t *to = base + out;
        for (uint32_t i = fours; i; --i, from += 16, to += 16) {
          __builtin_prefetch(from + 256);
          PutRow<4>(to, block.Step(Row<4>(from), state));
        }
        band = state[0], low = state[1];
      }
      double l = low, b = band, h = 0, diff = 0;
      for (uint32_t at = fours * 16, end = n * 4; at != end; at += 4) {
        diff = LoadF(base, in + at) - l;
        h = diff - double(q) * b;
        b += h * f;
        l += b * f;
        StoreF(base, out + at, float(Output<M>(l, b, h)));
      }
      low = l, band = b, high = h, d = diff;
    });
    mark(out, n * 4);
    ctx.r9.u64 = uint64_t(in) - uint64_t(out);
    ctx.r10.u64 = uint64_t(uint32_t(out + n * 4)) + 16;
    ctx.r11.u64 = uint32_t(out + n * 4);
    ctx.ctr.u64 = 0;
    // the last compare of the loop: cmpwi cr6, r8 (mode) against 0 when it stored low, else against 2 / 1
    ctx.cr6.template compare<int32_t>(mode, mode == 0 ? 0 : mode == 2 ? 2 : 1, ctx.xer);
    ctx.f9.f64 = d;
    ctx.f12.f64 = ModeOf(mode) == kNotch ? low + high : high;
  } else {
    ctx.cr6.template compare<uint32_t>(n, 0, ctx.xer);
  }
  StoreF(base, low_p, float(low));
  mark(low_p, 4);
  StoreF(base, band_p, float(band));
  mark(band_p, 4);
  ctx.r6.u64 = band_p;
  ctx.r7.u64 = low_p;
  ctx.r8.u64 = uint32_t(mode);
  ctx.f0.f64 = band;
  ctx.f10.f64 = q;
  ctx.f11.f64 = f;
  ctx.f13.f64 = low;
}

// 'fours' times four rows of two channels.
template <Mode M> void FilterPairs(const uint8_t *in, uint8_t *out, uint8_t *low_p, uint8_t *band_p, uint32_t fours, float f, float q) {
  const Block block = MakeBlock<M>(f, q);
  float64x2_t a = {LoadF(band_p, 0), LoadF(low_p, 0)}, b = {LoadF(band_p, 4), LoadF(low_p, 4)};
  for (; fours; --fours, in += 32, out += 32) {
    __builtin_prefetch(in + 256);
    const float32x4_t r0 = Row<4>(in), r1 = Row<4>(in + 16);
    const float32x4_t ya = block.Step(vuzp1q_f32(r0, r1), a), yb = block.Step(vuzp2q_f32(r0, r1), b);
    PutRow<4>(out, vzip1q_f32(ya, yb));
    PutRow<4>(out + 16, vzip2q_f32(ya, yb));
  }
  StoreF(band_p, 0, float(a[0])), StoreF(low_p, 0, float(a[1]));
  StoreF(band_p, 4, float(b[0])), StoreF(low_p, 4, float(b[1]));
}

// 'frames' rows of C channels (3 to 8) side by side.
struct Side {
  float32x4_t low, band;
  // band += f x - f low - f q band; low += f f x - f f low + f (1 - f q) band
  template <Mode M> [[gnu::always_inline]] float32x4_t Step(float32x4_t x, const float32x4_t c, float q) {  // c: f, f q, f f, f (1 - f q)
    const float32x4_t d = vsubq_f32(x, low), before = band;
    const float32x4_t to_band = vfmsq_laneq_f32(vmulq_laneq_f32(d, c, 0), before, c, 1);
    const float32x4_t to_low = vfmaq_laneq_f32(vmulq_laneq_f32(d, c, 2), before, c, 3);
    band = vaddq_f32(band, to_band);
    low = vaddq_f32(low, to_low);
    if constexpr (M == kLow) return low;
    else if constexpr (M == kBand) return band;
    const float32x4_t high = vfmsq_n_f32(d, before, q);
    return Output<M>(low, band, high);
  }
};
template <Mode M, uint32_t C>
void FilterRows(const uint8_t *in, uint8_t *out, uint8_t *low_p, uint8_t *band_p, uint32_t frames, float f, float q) {
  constexpr uint32_t kA = C < 4 ? C : 4, kB = C - kA;
  const double df = f, dq = q;
  const float32x4_t c = {f, float(df * dq), float(df * df), float(df * (1 - df * dq))};
  Side s0{Row<kA>(low_p), Row<kA>(band_p)}, s1{};
  if constexpr (kB) s1 = {Row<kB>(low_p + 16), Row<kB>(band_p + 16)};
  for (; frames; --frames, in += C * 4, out += C * 4) {
    const float32x4_t x0 = Row<kA>(in);
    if constexpr (kB) {
      const float32x4_t x1 = Row<kB>(in + 16);
      PutRow<kA>(out, s0.template Step<M>(x0, c, q));
      PutRow<kB>(out + 16, s1.template Step<M>(x1, c, q));
    } else {
      PutRow<kA>(out, s0.template Step<M>(x0, c, q));
    }
  }
  PutRow<kA>(low_p, s0.low);
  PutRow<kA>(band_p, s0.band);
  if constexpr (kB) PutRow<kB>(low_p + 16, s1.low), PutRow<kB>(band_p + 16, s1.band);
}

// sub_829C7178(r3 = the filter): interleaved channels. [r3+0] input, [r3+4] output, [r3+8] low states, [r3+12] band
// states (one per channel), [r3+16] samples in all, [r3+20] channels, [r3+24] mode, [r3+28] f, [r3+32] q.
template <class Ctx, class Mark> void FilterInterleaved(Ctx &ctx, uint8_t *base, Mark &&mark) {
  const uint32_t s = ctx.r3.u32;
  const float f = LoadF(base, s + 28), q = LoadF(base, s + 32);
  const uint32_t total = LoadU(base, s + 16), channels = LoadU(base, s + 20);
  const uint32_t in = LoadU(base, s + 0), out = LoadU(base, s + 4);
  const uint32_t low = LoadU(base, s + 8), band = LoadU(base, s + 12);
  const int32_t mode = int32_t(LoadU(base, s + 24));
  const uint32_t frames = channels ? total / channels : 0;
  ctx.fpscr.disableFlushMode();
  ctx.r12.u64 = ctx.lr;
  ctx.f10.f64 = q;
  ctx.f11.f64 = f;
  ctx.r7.u64 = channels;
  ctx.r9.u64 = low;
  ctx.cr0.template compare<int32_t>(int32_t(frames), 0, ctx.xer);
  ctx.r10.u64 = frames;
  ctx.r6.u64 = out;
  ctx.r8.u64 = in;
  ctx.r11.u64 = out;
  if (frames == 0)
    return;
  // All but the last row (of two channels: the last one to four) as vectors; the last one (and everything where the blocks overlap) a value at a time.
  const uint32_t row = channels * 4;
  const uint64_t bytes = uint64_t(frames) * row;
  uint32_t done = 0;
  if (channels <= 8 && frames > 1 && (in == out || Apart(in, bytes, out, bytes)) && Apart(low, row, band, row) && Apart(low, row, out, bytes) &&
      Apart(band, row, out, bytes) && Apart(low, row, in, bytes) && Apart(band, row, in, bytes)) {
    done = channels == 2 ? (frames - 1) & ~3u : frames - 1;
    ForMode(mode, [&]<Mode M>() {
      const auto rows = [&]<uint32_t C>() { FilterRows<M, C>(base + in, base + out, base + low, base + band, done, f, q); };
      switch (channels) {
      case 1: done = 0; break;  // (the mixer has the other loop for one channel)
      case 2: FilterPairs<M>(base + in, base + out, base + low, base + band, done / 4, f, q); break;
      case 3: rows.template operator()<3>(); break;
      case 4: rows.template operator()<4>(); break;
      case 5: rows.template operator()<5>(); break;
      case 6: rows.template operator()<6>(); break;
      case 7: rows.template operator()<7>(); break;
      default: rows.template operator()<8>(); break;
      }
    });
  }
  float d = 0, b = 0, h = 0, l = 0;
  for (; done < frames; ++done) {
    const uint32_t at = done * row;
    for (uint32_t c = 0; c < row; c += 4) {
      const float low_s = LoadF(base, low + c);
      const float x = LoadF(base, in + at + c);
      d = LoadF(base, band + c);
      h = Fma(-d, q, x - low_s);
      b = Fma(h, f, d);
      StoreF(base, band + c, b);
      l = Fma(b, f, low_s);
      StoreF(base, low + c, l);
      if (ModeOf(mode) == kNotch)
        b = l + h;
      StoreF(base, out + at + c, mode == 2 ? h : mode == 0 ? l : b);
    }
  }
  mark(out, uint32_t(bytes));
  mark(low, row);
  mark(band, row);
  const uint64_t last = uint64_t(out) + uint64_t(frames - 1) * row;  // the last row's output
  ctx.r3.u64 = uint64_t(in) - uint64_t(out);
  ctx.r4.u64 = uint64_t(in) - uint64_t(out) - uint64_t(low) + last;
  ctx.r5.u64 = last - uint64_t(low);
  ctx.r6.u64 = last + row;
  ctx.r8.u64 = uint64_t(band) - uint64_t(low);
  ctx.r10.u64 = 0;
  ctx.r11.u64 = uint64_t(low) + row;
  ctx.ctr.u64 = 0;
  ctx.xer.ca = true;
  ctx.cr0.template compare<int32_t>(0, 0, ctx.xer);
  ctx.cr6.template compare<int32_t>(mode, mode == 2 ? 2 : mode == 0 ? 0 : 1, ctx.xer);
  ctx.f0.f64 = b;
  ctx.f9.f64 = d;
  ctx.f12.f64 = l;
  ctx.f13.f64 = h;
}

}  // namespace fnxf_xiii::native_audio
#endif  // __aarch64__
