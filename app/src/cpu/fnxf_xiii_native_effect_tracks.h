// fnxf_xiii (2026-12-21): the effect workers' key-track walk, sub_827720F0, as native code (its three helpers
// sub_827720A0 / sub_82772068 / sub_827720C0 inlined). The hook: fnxf_xiii_native_effect_tracks.cpp. The same function
// as fnxf_xiii_lr's sub_82C76D00 (fnxf_xiii_lr_native_effect_tracks), compiled differently: no stack cookie, a 288-byte
// frame, other registers and stack temporaries, the helpers called rather than inlined, the indirect calls without
// promoted targets. So this file follows FF XIII's own generated code, not LR's native.
//
// What the function does. r3 is a track set (+4: the tracks' tables, +16: an array of pointers to the tracks'
// objects), r4 the effect's record (+0: a header with the number of tracks at +8; +8: the effect type, whose byte +1
// bit 3 and bit 4 are flags and whose words +32 / +36 are the two functions it calls; +12: a word that selects the
// "objects with a word at +40" form; +36: a byte the functions get), r5 a time offset, r6 the current time. For each
// track: its key count (sub_827720A0), its current key (the object's halfword +24, negative: not started) and the keys
// passed since the last call (+28); every key whose time (sub_82772068) is not after the current time is passed with
// the type's +36 function (the previous key's value and this key's, sub_827720C0, and the time between them), then the
// type's +32 function evaluates the track at the current time (the object's float +20: the time since the current
// key). The functions are game code (indirect calls, as the game makes them).
//
// The four forms of the game's code (selector word zero or not, flag bit 3 clear or set) are two templates here, each
// the game's instructions in order: the same guest loads and stores (the stack slots the called functions get pointers
// to and the conversions' temporaries included, the store cards as the generated code marks them), the same values in
// the context's volatile registers (r3..r10, f1, f13), lr and the flush mode at every call, and at the return. What
// changes: the helpers are inlined, the guest's saved and loop registers are C++ locals, a temporary stored and read
// back with no call between is not read back, and at the start the objects of the first eight tracks (the game reads
// all their pointers) are prefetched, so the misses of the call's first loads and of its objects overlap instead of
// coming one after another (the memtrace census of 2026-12-21: 7.4 % of the effect workers' modelled memory cost).
// The test: _claude/effect_tracks (qemu-aarch64, the generated function against this one, every call's context and
// the guest memory compared).
//
// Guest addresses in this file's code are written 0x8277'217Cu: tools/direct_calls.py takes any 8-digit 82 number in
// app/src's code for a hooked function's name.
#pragma once

#include <bit>
#include <cstdint>

namespace fnxf_xiii::native_effect_tracks {

// lis r11,-32239; lfs -30696(r11) and lis r10,-32245; lfs -28872(r10): two floats of the image's read-only data (the
// generated code loads them: FF XIII's tree has no tools/ro_constants.py step), here the values those words hold (FF
// XIII's image dump): the time scale, and the time the first key's call and the B / D forms' slots start from
inline double TimeScale() { return double(std::bit_cast<float>(0x3951B717u)); }  // 0x82108818
inline double StartTime() { return double(std::bit_cast<float>(0u)); }           // 0x820A8F38
constexpr int64_t kStartHigh = -2113208320;  // lis r10,-32245 (ctx.r10 when a form starts)
constexpr uint32_t kKeysToPrefetch = 8;

#define FX_STORE_U16_CARD(ea, v)               \
  do {                                         \
    const uint32_t fx_ea_ = (uint32_t)(ea);    \
    REX_STORE_U16(fx_ea_, (uint16_t)(v));      \
    REX_CARD(fx_ea_);                          \
  } while (0)
#define FX_STORE_U32_CARD(ea, v)               \
  do {                                         \
    const uint32_t fx_ea_ = (uint32_t)(ea);    \
    REX_STORE_U32(fx_ea_, (uint32_t)(v));      \
    REX_CARD(fx_ea_);                          \
  } while (0)
#define FX_STORE_F32(ea, d) REX_STORE_U32((ea), std::bit_cast<uint32_t>(float(d)))

// sub_827720A0: track r4's key count.
[[gnu::always_inline]] inline void KeyCount(PPCContext& __restrict ctx, uint8_t* base, uint32_t lr) {
  ctx.lr = lr;
  ctx.r10.u64 = REX_LOAD_U32(ctx.r3.u32 + 4);
  uint64_t r11 = uint32_t(ctx.r4.u32 << 4);
  ctx.r10.u64 = REX_LOAD_U32(ctx.r10.u32 + 0);
  ctx.r10.u64 = REX_LOAD_U32(ctx.r10.u32 + 4);
  r11 = ctx.r10.u64 + r11;
  ctx.r3.u64 = REX_LOAD_U16(uint32_t(r11) + 12);
}

// sub_82772068: the time of track r4's key r5 (-1 past the last key).
[[gnu::always_inline]] inline void KeyTime(PPCContext& __restrict ctx, uint8_t* base, uint32_t lr) {
  ctx.lr = lr;
  ctx.r10.u64 = REX_LOAD_U32(ctx.r3.u32 + 4);
  uint64_t r11 = uint32_t(ctx.r4.u32 << 4);
  ctx.r10.u64 = REX_LOAD_U32(ctx.r10.u32 + 0);
  ctx.r10.u64 = REX_LOAD_U32(ctx.r10.u32 + 4);
  r11 = ctx.r10.u64 + r11;
  ctx.r10.u64 = REX_LOAD_U16(uint32_t(r11) + 12);
  if (ctx.r5.u32 < ctx.r10.u32) {
    r11 = REX_LOAD_U32(uint32_t(r11) + 4);
    ctx.r10.u64 = uint32_t(ctx.r5.u32 << 2);
    ctx.r3.u64 = REX_LOAD_U32(uint32_t(r11) + ctx.r10.u32);
  } else {
    ctx.r3.s64 = -1;
  }
}

// sub_827720C0: the address of track r4's key r5's value.
[[gnu::always_inline]] inline void KeyValue(PPCContext& __restrict ctx, uint8_t* base, uint32_t lr) {
  ctx.lr = lr;
  uint64_t r11 = REX_LOAD_U32(ctx.r3.u32 + 4);
  ctx.r9.u64 = uint32_t(ctx.r4.u32 << 4);
  ctx.r10.u64 = uint32_t(ctx.r4.u32 << 1);
  ctx.r8.u64 = REX_LOAD_U32(uint32_t(r11) + 0);
  r11 = REX_LOAD_U32(uint32_t(r11) + 28);
  ctx.r8.u64 = REX_LOAD_U32(ctx.r8.u32 + 4);
  const int64_t stride = int16_t(REX_LOAD_U16(uint32_t(r11) + ctx.r10.u32));
  ctx.r9.u64 = REX_LOAD_U32(ctx.r8.u32 + ctx.r9.u32);
  ctx.r10.s64 = int64_t(int32_t(stride)) * int64_t(ctx.r5.s32);
  r11 = REX_LOAD_U32(ctx.r9.u32 + 0);
  ctx.r3.u64 = ctx.r10.u64 + r11;
}

// An integer as the game converts it through a stack temporary (std; lfd; fcfid; frsp): the store, then the value.
[[gnu::always_inline]] inline double ToSingle(uint8_t* base, uint32_t ea, uint64_t v) {
  REX_STORE_U64(ea, v);
  return double(float(double(int64_t(v))));
}

// The values the four forms share.
struct Call {
  uint64_t r31;  // the track set
  uint64_t r23;  // the effect type
  uint64_t r22;  // the time offset
  uint64_t r21;  // the current time
  uint64_t r19;  // the tracks left
};

// The return addresses of the calls of one form (the four forms' code is the same apart from these, the stack
// temporaries and, for C and D, the objects they take).
struct ReturnsAC {
  uint32_t count, first_value, first, time, previous_time, previous_value, value, passed, last_time, last_value,
      evaluate;
};
constexpr ReturnsAC kReturnsA{0x8277'217Cu, 0x8277'21A8u, 0x8277'21C8u, 0x8277'2200u, 0x8277'221Cu, 0x8277'2240u,
                              0x8277'2250u, 0x8277'2268u, 0x8277'2290u, 0x8277'22B4u, 0x8277'22D0u};
constexpr ReturnsAC kReturnsC{0x8277'2554u, 0x8277'2580u, 0x8277'25A0u, 0x8277'25D8u, 0x8277'25F4u, 0x8277'2618u,
                              0x8277'2628u, 0x8277'2640u, 0x8277'2668u, 0x8277'268Cu, 0x8277'26A8u};

// The selector zero (the game's 82772164..827722E0: A) or not (82772530..827726B8: C), flag bit 3 clear: the
// functions get r1+80; C takes only the objects whose word +40 is set and gives the functions the object + 48.
template <bool kC>
inline void FormAC(PPCContext& __restrict ctx, uint8_t* base, Call c) {
  constexpr ReturnsAC lr = kC ? kReturnsC : kReturnsA;
  constexpr uint32_t kSpanTmp = kC ? 104 : 88, kLastTmp = 96;
  ctx.r10.s64 = kStartHigh;
  ctx.fpscr.disableFlushMode();
  const double f31 = TimeScale();
  const double f30 = StartTime();
  uint64_t r30 = 0, r22 = 0;
  for (;;) {
    do {
      const uint64_t array = REX_LOAD_U32(uint32_t(c.r31) + 16);
      const uint64_t r27 = REX_LOAD_U32(uint32_t(r22) + uint32_t(array));
      if constexpr (kC) {
        if (int32_t(REX_LOAD_U32(uint32_t(r27) + 40)) == 0) break;
      }
      ctx.r4.u64 = r30;
      ctx.r3.u64 = c.r31;
      const uint64_t r25 = uint64_t(int64_t(r27) + (kC ? 48 : 32));
      KeyCount(ctx, base, lr.count);
      const int64_t key = int16_t(REX_LOAD_U16(uint32_t(r27) + 24));
      uint64_t r29 = ctx.r3.u32 & 0xFFFF;
      uint64_t r26;
      if (int32_t(key) < 0) {
        if (int32_t(r29) == 0) break;
        FX_STORE_U16_CARD(uint32_t(r27) + 24, 0);
        ctx.r5.s64 = 0;
        ctx.r3.u64 = c.r31;
        r26 = 0;
        KeyValue(ctx, base, lr.first_value);
        const uint32_t target = REX_LOAD_U32(uint32_t(c.r23) + 36);
        ctx.r5.u64 = ctx.r3.u64;
        ctx.fpscr.disableFlushMode();
        ctx.f1.f64 = f30;
        ctx.r4.u64 = ctx.r3.u64;
        ctx.r7.s64 = ctx.r1.s64 + 80;
        ctx.r3.u64 = r25;
        ctx.lr = lr.first;
        REX_CALL_INDIRECT_FUNC(target);
      } else {
        ctx.r10.u64 = REX_LOAD_U16(uint32_t(r27) + 28);
        REX_STORE_U16(uint32_t(r27) + 28, uint16_t(0));
        r26 = ctx.r10.u64 + uint64_t(key);
        FX_STORE_U16_CARD(uint32_t(r27) + 24, r26);
      }
      const int64_t r24 = int64_t(r29) - 1;
      r29 = r26;
      if (int32_t(r26) < int32_t(r24)) {
        uint64_t r28 = uint64_t(int64_t(r26) + 1);
        do {
          ctx.r5.u64 = r28;
          ctx.r4.u64 = r30;
          ctx.r3.u64 = c.r31;
          KeyTime(ctx, base, lr.time);
          ctx.r9.u64 = ctx.r3.u64;
          if (ctx.r3.s32 > int32_t(c.r21)) break;
          ctx.r5.s64 = int64_t(r28) - 1;
          ctx.r3.u64 = c.r31;
          ctx.r7.s64 = ctx.r1.s64 + 80;
          KeyTime(ctx, base, lr.previous_time);
          const uint64_t span = uint64_t(int64_t(int32_t(ctx.r9.u64 - ctx.r3.u64)));
          ctx.r3.u64 = c.r31;
          const double f0 = ToSingle(base, ctx.r1.u32 + kSpanTmp, span);
          ctx.fpscr.disableFlushMode();
          ctx.f1.f64 = double(float(f0 * f31));
          KeyValue(ctx, base, lr.previous_value);
          ctx.r6.u64 = ctx.r3.u64;
          ctx.r5.u64 = r28;
          ctx.r3.u64 = c.r31;
          KeyValue(ctx, base, lr.value);
          const uint32_t target = REX_LOAD_U32(uint32_t(c.r23) + 36);
          ctx.r4.u64 = ctx.r3.u64;
          ctx.r3.u64 = r25;
          ctx.r5.u64 = ctx.r6.u64;
          ctx.lr = lr.passed;
          REX_CALL_INDIRECT_FUNC(target);
          r29 = uint64_t(int64_t(r29) + 1);
          r28 = uint64_t(int64_t(r28) + 1);
        } while (int32_t(r29) < int32_t(r24));
      }
      ctx.r5.u64 = r29;
      FX_STORE_U16_CARD(uint32_t(r27) + 28, r29 - r26);
      ctx.r4.u64 = r30;
      ctx.r3.u64 = c.r31;
      KeyTime(ctx, base, lr.last_time);
      {
        const uint64_t since = uint64_t(int64_t(int32_t(c.r21 - ctx.r3.u64)));
        ctx.r3.u64 = c.r31;
        const double f0 = ToSingle(base, ctx.r1.u32 + kLastTmp, since);
        ctx.fpscr.disableFlushMode();
        ctx.f1.f64 = double(float(f0 * f31));
      }
      KeyValue(ctx, base, lr.last_value);
      ctx.fpscr.disableFlushMode();
      FX_STORE_U32_CARD(uint32_t(r27) + 20, std::bit_cast<uint32_t>(float(ctx.f1.f64)));
      ctx.r4.u64 = ctx.r3.u64;
      ctx.r6.s64 = ctx.r1.s64 + 80;
      const uint32_t target = REX_LOAD_U32(uint32_t(c.r23) + 32);
      ctx.r3.u64 = r25;
      ctx.lr = lr.evaluate;
      REX_CALL_INDIRECT_FUNC(target);
    } while (false);
    c.r19 = uint64_t(int64_t(c.r19) - 1);
    if (int32_t(c.r19) == 0) return;
    r30 = uint64_t(int64_t(r30) + 1);
    r22 = uint64_t(int64_t(r22) + 4);
  }
}

struct ReturnsBD {
  uint32_t count, first_value, first, time, previous_value, previous_time, key, value, passed, last_time, last_value,
      evaluate;
};
constexpr ReturnsBD kReturnsB{0x8277'231Cu, 0x8277'2348u, 0x8277'2374u, 0x8277'23CCu, 0x8277'23ECu, 0x8277'23F8u,
                              0x8277'2454u, 0x8277'2474u, 0x8277'248Cu, 0x8277'24B8u, 0x8277'24DCu, 0x8277'2500u};
constexpr ReturnsBD kReturnsD{0x8277'2700u, 0x8277'272Cu, 0x8277'2758u, 0x8277'27B0u, 0x8277'27D0u, 0x8277'27DCu,
                              0x8277'2838u, 0x8277'2858u, 0x8277'2870u, 0x8277'289Cu, 0x8277'28C0u, 0x8277'28E4u};

// The forms with flag bit 3 set: the functions get r1+112, five words: the byte +36, flag bit 4, and three floats
// (+120 / +124 the times this form keeps between the calls, +128 the time offset's). The selector zero
// (82772304..82772510: B) or not (827726DC..827728F4: D); D takes only the objects whose word +40 is set and gives the
// functions the object + 48. The loop's key is kept in r7, as the game's code keeps it.
template <bool kD>
inline void FormBD(PPCContext& __restrict ctx, uint8_t* base, Call c) {
  constexpr ReturnsBD lr = kD ? kReturnsD : kReturnsB;
  constexpr uint32_t kOffsetTmp = kD ? 104 : 96, kSpanTmp = kD ? 96 : 88, kKeyOffsetTmp = kD ? 88 : 80,
                     kLastTmp = kD ? 80 : 104;
  ctx.r10.s64 = kStartHigh;
  ctx.fpscr.disableFlushMode();
  const double f31 = StartTime();
  const double f30 = TimeScale();
  uint64_t r30 = 0, r24 = 0;
  for (;;) {
    do {
      const uint64_t array = REX_LOAD_U32(uint32_t(c.r31) + 16);
      const uint64_t r28 = REX_LOAD_U32(uint32_t(r24) + uint32_t(array));
      if constexpr (kD) {
        if (int32_t(REX_LOAD_U32(uint32_t(r28) + 40)) == 0) break;
      }
      ctx.r4.u64 = r30;
      ctx.r3.u64 = c.r31;
      const uint64_t r27 = uint64_t(int64_t(r28) + (kD ? 48 : 32));
      KeyCount(ctx, base, lr.count);
      const int64_t key = int16_t(REX_LOAD_U16(uint32_t(r28) + 24));
      uint64_t r29 = ctx.r3.u32 & 0xFFFF;
      uint64_t r26;
      if (int32_t(key) < 0) {
        if (int32_t(r29) == 0) break;
        FX_STORE_U16_CARD(uint32_t(r28) + 24, 0);
        ctx.r5.s64 = 0;
        ctx.r3.u64 = c.r31;
        r26 = 0;
        KeyValue(ctx, base, lr.first_value);
        ctx.fpscr.disableFlushMode();
        FX_STORE_F32(ctx.r1.u32 + 120, f31);
        FX_STORE_F32(ctx.r1.u32 + 124, f31);
        const uint32_t target = REX_LOAD_U32(uint32_t(c.r23) + 36);
        FX_STORE_F32(ctx.r1.u32 + 128, f31);
        ctx.r5.u64 = ctx.r3.u64;
        ctx.r4.u64 = ctx.r3.u64;
        ctx.f1.f64 = f31;
        ctx.r7.s64 = ctx.r1.s64 + 112;
        ctx.r3.u64 = r27;
        ctx.lr = lr.first;
        REX_CALL_INDIRECT_FUNC(target);
      } else {
        ctx.r10.u64 = REX_LOAD_U16(uint32_t(r28) + 28);
        REX_STORE_U16(uint32_t(r28) + 28, uint16_t(0));
        r26 = ctx.r10.u64 + uint64_t(key);
        FX_STORE_U16_CARD(uint32_t(r28) + 24, r26);
        ctx.fpscr.disableFlushMode();
        FX_STORE_F32(ctx.r1.u32 + 124, f31);
      }
      const int64_t r25 = int64_t(r29) - 1;
      {
        const double f0 = ToSingle(base, ctx.r1.u32 + kOffsetTmp, uint64_t(int64_t(int32_t(c.r22))));
        ctx.r7.u64 = r26;
        ctx.fpscr.disableFlushMode();
        FX_STORE_F32(ctx.r1.u32 + 128, double(float(f0 * f30)));
      }
      if (int32_t(r26) < int32_t(r25)) {
        do {
          r29 = ctx.r7.u64 + 1;
          ctx.r4.u64 = r30;
          ctx.r5.u64 = r29;
          ctx.r3.u64 = c.r31;
          KeyTime(ctx, base, lr.time);
          ctx.r6.u64 = ctx.r3.u64;
          if (ctx.r3.s32 > int32_t(c.r21)) break;
          ctx.fpscr.disableFlushMode();
          {
            const double f0 = double(REX_LOAD_F32(ctx.r1.u32 + 124));
            ctx.r5.u64 = ctx.r7.u64;
            FX_STORE_F32(ctx.r1.u32 + 120, f0);
          }
          ctx.r3.u64 = c.r31;
          KeyValue(ctx, base, lr.previous_value);
          const uint64_t r18 = ctx.r3.u64;
          ctx.r3.u64 = c.r31;
          KeyTime(ctx, base, lr.previous_time);
          const uint64_t key_offset = uint64_t(int64_t(int32_t((ctx.r6.u64 - c.r21) + c.r22)));
          ctx.r10.u64 = ctx.r6.u64 - ctx.r3.u64;
          ctx.r9.u64 = REX_LOAD_U32(uint32_t(c.r23) + 32);
          ctx.r10.s64 = ctx.r10.s32;
          REX_STORE_U64(ctx.r1.u32 + kSpanTmp, ctx.r10.u64);
          ctx.fpscr.disableFlushMode();
          REX_STORE_U64(ctx.r1.u32 + kKeyOffsetTmp, key_offset);
          ctx.f13.u64 = key_offset;
          const double f0 = double(float(double(ctx.r10.s64)));
          ctx.r4.u64 = r18;
          ctx.f13.f64 = double(ctx.f13.s64);
          ctx.r6.s64 = ctx.r1.s64 + 112;
          ctx.r3.u64 = r27;
          ctx.f13.f64 = double(float(ctx.f13.f64));
          const double f29 = double(float(f0 * f30));
          FX_STORE_F32(ctx.r1.u32 + 124, double(float(ctx.f13.f64 * f30)));
          ctx.f1.f64 = f29;
          ctx.lr = lr.key;
          REX_CALL_INDIRECT_FUNC(ctx.r9.u32);
          ctx.fpscr.disableFlushMode();
          FX_STORE_F32(ctx.r1.u32 + 120, double(REX_LOAD_F32(ctx.r1.u32 + 124)));
          ctx.r5.u64 = r29;
          ctx.r4.u64 = r30;
          ctx.f1.f64 = f29;
          ctx.r3.u64 = c.r31;
          ctx.r7.s64 = ctx.r1.s64 + 112;
          KeyValue(ctx, base, lr.value);
          const uint32_t target = REX_LOAD_U32(uint32_t(c.r23) + 36);
          ctx.r4.u64 = ctx.r3.u64;
          ctx.r3.u64 = r27;
          ctx.r5.u64 = r18;
          ctx.lr = lr.passed;
          REX_CALL_INDIRECT_FUNC(target);
          ctx.r7.u64 = r29;
        } while (int32_t(r29) < int32_t(r25));
      }
      {
        const uint64_t passed = ctx.r7.u64 - r26;
        ctx.fpscr.disableFlushMode();
        FX_STORE_F32(ctx.r1.u32 + 120, double(REX_LOAD_F32(ctx.r1.u32 + 124)));
        ctx.r5.u64 = ctx.r7.u64;
        FX_STORE_U16_CARD(uint32_t(r28) + 28, passed);
      }
      ctx.r4.u64 = r30;
      ctx.r3.u64 = c.r31;
      KeyTime(ctx, base, lr.last_time);
      {
        const uint64_t since = uint64_t(int64_t(int32_t(c.r21 - ctx.r3.u64)));
        ctx.r3.u64 = c.r31;
        const double f0 = ToSingle(base, ctx.r1.u32 + kLastTmp, since);
        ctx.fpscr.disableFlushMode();
        ctx.f1.f64 = double(float(f0 * f30));
      }
      KeyValue(ctx, base, lr.last_value);
      ctx.fpscr.disableFlushMode();
      FX_STORE_U32_CARD(uint32_t(r28) + 20, std::bit_cast<uint32_t>(float(ctx.f1.f64)));
      ctx.r4.u64 = ctx.r3.u64;
      {
        const double f0 = double(REX_LOAD_F32(ctx.r1.u32 + 128));
        ctx.r6.s64 = ctx.r1.s64 + 112;
        ctx.r3.u64 = r27;
        const uint32_t target = REX_LOAD_U32(uint32_t(c.r23) + 32);
        FX_STORE_F32(ctx.r1.u32 + 124, f0);
        ctx.lr = lr.evaluate;
        REX_CALL_INDIRECT_FUNC(target);
      }
    } while (false);
    c.r19 = uint64_t(int64_t(c.r19) - 1);
    if (int32_t(c.r19) == 0) return;
    r30 = uint64_t(int64_t(r30) + 1);
    r24 = uint64_t(int64_t(r24) + 4);
  }
}

// The objects of the first tracks into the cache (their pointers are the ones the loop reads first; the game reads
// every pointer up to the count, so these reads are the game's own). Their halfwords +20..+28 and, in the selector's
// forms, the word +40.
[[gnu::always_inline]] inline void PrefetchObjects(uint8_t* base, uint32_t set, uint32_t count) {
  const uint32_t array = REX_LOAD_U32(set + 16);
  const uint32_t n = count < kKeysToPrefetch ? count : kKeysToPrefetch;
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t object = REX_LOAD_U32(array + 4 * i);
    __builtin_prefetch(REX_RAW_ADDR(object + 20), 1, 3);
    __builtin_prefetch(REX_RAW_ADDR(object + 44), 1, 3);
  }
}

// sub_827720F0.
inline void Run(PPCContext& __restrict ctx, uint8_t* base) {
  // the prologue: f29..f31 saved (the generated code stores its zeroed locals), the frame (288 bytes) and its back chain
  ctx.fpscr.disableFlushMode();
  REX_STORE_U64(ctx.r1.u32 + -144, uint64_t(0));
  REX_STORE_U64(ctx.r1.u32 + -136, uint64_t(0));
  REX_STORE_U64(ctx.r1.u32 + -128, uint64_t(0));
  {
    const uint32_t ea = -288 + ctx.r1.u32;
    REX_STORE_U32(ea, ctx.r1.u32);
    ctx.r1.u32 = ea;
  }
  Call c;
  c.r31 = ctx.r3.u64;
  c.r22 = ctx.r5.u64;
  c.r21 = ctx.r6.u64;
  {
    const uint32_t header = REX_LOAD_U32(ctx.r4.u32 + 0);
    c.r19 = REX_LOAD_U16(header + 8);
  }
  if (int32_t(c.r19) > 0) {
    PrefetchObjects(base, uint32_t(c.r31), uint32_t(c.r19));
    c.r23 = REX_LOAD_U32(ctx.r4.u32 + 8);
    ctx.r10.u64 = REX_LOAD_U32(ctx.r4.u32 + 12);
    const uint32_t byte36 = REX_LOAD_U8(ctx.r4.u32 + 36);
    const bool on_word_40 = ctx.r10.s32 != 0;
    ctx.r10.u64 = REX_LOAD_U8(uint32_t(c.r23) + 1);
    ctx.r9.u64 = ctx.r10.u32 & 0x8u;
    if (ctx.r9.u32 == 0) {
      REX_STORE_U32(ctx.r1.u32 + 80, byte36);
      if (on_word_40)
        FormAC<true>(ctx, base, c);
      else
        FormAC<false>(ctx, base, c);
    } else {
      REX_STORE_U32(ctx.r1.u32 + 112, byte36);
      REX_STORE_U32(ctx.r1.u32 + 116, (ctx.r10.u32 >> 4) & 0x1u);
      if (on_word_40)
        FormBD<true>(ctx, base, c);
      else
        FormBD<false>(ctx, base, c);
    }
  }
  // the epilogue: the frame gone (f29..f31 restored into the generated code's locals: nothing to do here)
  ctx.r1.s64 = ctx.r1.s64 + 288;
  ctx.fpscr.disableFlushMode();
}

#undef FX_STORE_U16_CARD
#undef FX_STORE_U32_CARD
#undef FX_STORE_F32

}  // namespace fnxf_xiii::native_effect_tracks
