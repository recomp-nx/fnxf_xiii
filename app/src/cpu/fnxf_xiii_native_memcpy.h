// fnxf_xiii (2026-12-21): the game's sub_82984D70 in native code (fnxf_xiii_native_memcpy), fnxf_xiii_lr's native of
// 2026-12-06 for FF XIII. FF XIII's sub_82984D70 is LR's sub_82D3DE70 with one block of five instructions in another
// place (the same operations) and its constant at another address. The 2026-12-21 memtrace census of the audio mixer's
// thread: 4.1 % of its modelled memory cost.
//
// The game's code: an XMemCpy-style forward copy (r3 the destination, r4 the source, r5 bytes; returns r3). Under 16
// bytes a doubleword, words (sub_82971A28, the CRT memcpy) and a byte loop stepping by a word of its data (0x82AA6C1C,
// 1 in the game); from 16 bytes VMX: an aligning store, dcbzl of whole destination lines before they are written (only
// lines the copy writes whole), 128 bytes a pass, an unaligned source through sub_8298C1B0, a tail; it stores its
// permute vector at r1 + 96 of a 176-byte frame (so it clears the store card of that stack page).
// Here: memcpy when the two ranges are apart and the step word is 1 (else the game's code), the store cards of the
// destination and, from 16 bytes, of the stack page. The same bytes: _claude/native_audio/test_memcpy.cpp.
#pragma once
#include <cstdint>
#include <cstring>

namespace fnxf_xiii::native_memcpy {

inline uint32_t LoadU32(const uint8_t *p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}
// The host offset of a guest address, as the generated code's REX_PHYS_HOST_OFFSET: the 0xE0000000 view 4 KB on only on
// Windows and arm64 macOS; 0 on the Switch.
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
// the byte loop's step (lis r9,-32086; lwz r8,27676(r9)); written with a separator so tools/direct_calls.py does not
// take it for a hooked function
constexpr uint32_t kStepWord = 0x82AA'6C1Cu;

struct Call {
  uint32_t dst, src, n, stack;
};

template <typename Ctx>
inline bool Decode(const Ctx &ctx, const uint8_t *base, Call &c) {
  c.dst = ctx.r3.u32; c.src = ctx.r4.u32; c.n = ctx.r5.u32; c.stack = ctx.r1.u32;
  if (!OneView(c.dst, c.n) || !OneView(c.src, c.n)) return false;
  if (c.n && uint64_t(c.dst) < uint64_t(c.src) + c.n && uint64_t(c.src) < uint64_t(c.dst) + c.n) return false;
  return LoadU32(base + kStepWord) == 1;
}

inline void Run(uint8_t *base, const Call &c) {
  if (c.n) std::memcpy(base + PhysOffset(c.dst) + c.dst, base + PhysOffset(c.src) + c.src, c.n);
}

template <typename Mark>
inline void MarkWrites(const Call &c, Mark mark) {
  if (c.n) mark(c.dst, c.n);
  if (c.n >= 16) mark(c.stack - 176 + 96, 16);
}

}  // namespace fnxf_xiii::native_memcpy
