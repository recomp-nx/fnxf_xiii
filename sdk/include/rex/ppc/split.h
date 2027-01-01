// fnxf_xiii (2026-12-27): the split (NOTES.md): the game's drawing half runs on a thread of its own and sees the game's
// memory through a second window: the same memory but for the private ranges below (the game's heap and the image's data), of
// which it has a copy. The second window lies at the first one's address with kWindowBit set, so `base` says which one a
// function runs on.
//
// A store of the drawing goes to both copies (REX_SPLIT_STORE: one test of `base` for everybody else), but not over what the
// update has written since the split. Interlocked words
// live in the first window only. The copy is brought up to date by the store cards (tools/store_cards.py) between two frames.
#pragma once

#include <cstdint>
#include <cstring>

namespace rex::split {

inline constexpr unsigned kWindowBit = 37;
inline constexpr uint32_t kHeapBegin = 0x6A000000u, kHeapEnd = 0x70000000u;    // the game's heap
inline constexpr uint32_t kDataBegin = 0x82A50000u, kDataEnd = 0x82C40000u;    // the image after its code

constexpr bool Private(uint32_t ea) noexcept {
  return ea - kHeapBegin < kHeapEnd - kHeapBegin || ea - kDataBegin < kDataEnd - kDataBegin;
}
inline bool Second(const void* p) noexcept { return (reinterpret_cast<uintptr_t>(p) >> kWindowBit) & 1; }
// The first window's address of a pointer into either.
template <typename T>
inline T* Real(T* p) noexcept {
  return reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(p) & ~(uintptr_t(1) << kWindowBit));
}


// The state of the drawing (2026-12-30). The game keeps it in Direct3D's device (guest memory, physical: 0xA4490000, the same in both windows). Here it
// lives in a record of our own, laid out as the device is: our setters (app/src/cpu/fnxf_xiii_native_device.h) and the renderer know only that one.
// The device is brought up to date only when a function of the game's own that knows it is entered (REX_SPLIT_DEVICE: PayDevice), and what such a
// function writes there is taken into the record before it is used next (TakeDevice; its stores mark their 64-byte lines). Private words of the
// library (fences, flags, the ring) stay in the device alone. Only the two threads that draw have to do with it (g_state_owner, their r13).
inline constexpr uint32_t kDeviceAreaBytes = 0x4000u, kDeviceLine = 64, kDeviceLines = kDeviceAreaBytes / kDeviceLine;
inline uint32_t g_device_area = 0;          // the device's address, from the renderer (its first draw); 0: no record yet
inline uint8_t* g_device_host = nullptr;    // and in the first window
inline uint32_t g_state_owner[2] = {};
alignas(64) inline uint8_t g_state[kDeviceAreaBytes] = {};
alignas(64) inline uint8_t g_state_marks[kDeviceLines] = {};   // lines that became another since the renderer took them
alignas(64) inline uint8_t g_unpaid[kDeviceLines] = {};        // lines the device does not have yet
alignas(64) inline uint8_t g_device_marks[kDeviceLines] = {};  // lines of the device the game's code wrote
inline bool g_any_unpaid = false, g_device_touched = false;
inline int g_inside_device = 0;  // functions of the game's that know the device, one in the other
constexpr bool StateOffset(uint32_t o) noexcept { return (o >= 0x480u && o < 0x2A80u) || (o >= 0x2EC0u && o < 0x3440u); }
inline bool Owner(uint32_t r13) noexcept { return r13 == g_state_owner[0] || r13 == g_state_owner[1]; }
inline void NoteState(uint32_t offset) noexcept {
  const uint32_t line = offset / kDeviceLine;
  g_state_marks[line] = 1;
  g_unpaid[line] = 1;
  g_any_unpaid = true;
}
void PayDevice() noexcept;
void TakeDevice() noexcept;
inline bool InDevice(uint32_t ea) noexcept { return ea - g_device_area < kDeviceAreaBytes; }
[[gnu::always_inline]] inline void MarkDevice(uint32_t ea) noexcept {
  g_device_marks[(ea - g_device_area) / kDeviceLine] = 1;
  g_device_touched = true;
}
inline void MarkDevice(uint32_t ea, uint32_t bytes) noexcept {
  const uint32_t area = g_device_area;
  if (!bytes || uint64_t(ea) + bytes <= area || ea >= area + kDeviceAreaBytes) return;
  const uint32_t from = ea > area ? ea - area : 0;
  const uint64_t end = uint64_t(ea) + bytes - area;
  const uint32_t to = end < kDeviceAreaBytes ? uint32_t(end) : kDeviceAreaBytes;
  __builtin_memset(g_device_marks + from / kDeviceLine, 1, (to - 1) / kDeviceLine - from / kDeviceLine + 1);
  g_device_touched = true;
}
// Before a range is written that may be the device's.
inline void BeforeDevice(uint32_t ea) noexcept {
  if (g_any_unpaid && InDevice(ea)) PayDevice();
}
// What a function's stores may write: anything but the device, or the device too (REX_DEVICE_STORES() at its beginning).
struct NotDevice { static constexpr bool kDevice = false, kRecord = false; };
struct DeviceToo { static constexpr bool kDevice = true, kRecord = false; };
// or the shader constants, as functions of the engine's do without Direct3D (REX_RECORD_STORES()): what they mean for the device goes to the record.
struct RecordToo { static constexpr bool kDevice = false, kRecord = true; };
template <uint32_t N>
inline void StoreRecord(uint32_t ea, const void* bytes) noexcept {
  if (__builtin_expect(g_device_touched, 0)) TakeDevice();  // (it takes whole lines: this store's neighbours first)
  const uint32_t offset = ea - g_device_area;
  if (offset < 16) {  // the constants' marks: they add theirs to what the device has
    uint8_t v[16];
    __builtin_memcpy(v, bytes, N);
    for (uint32_t i = 0; i < N && offset + i < 16; ++i) g_state[offset + i] |= v[i];
    return;
  }
  if (!StateOffset(offset)) {
    __builtin_memcpy(g_device_host + offset, bytes, N);
    return;
  }
  if (__builtin_memcmp(g_state + offset, bytes, N) == 0) return;
  __builtin_memcpy(g_state + offset, bytes, N);
  NoteState(offset);
}
}  // namespace rex::split
using rex_split_where = rex::split::NotDevice;
#define REX_DEVICE_STORES() using rex_split_where [[maybe_unused]] = rex::split::DeviceToo
namespace rex::split {
// A load of such a function: the state's words from the record, its marks as none (what it adds to them goes to the record).
inline const uint8_t* LoadRecord(uint32_t ea) noexcept {
  const uint32_t offset = ea - g_device_area;
  if (offset >= kDeviceAreaBytes || !g_device_area || !(offset < 16 || StateOffset(offset))) return nullptr;
  if (g_device_touched) TakeDevice();
  return g_state + offset;
}
}  // namespace rex::split
#define REX_LOAD_RECORD_(x, type, swap, plain)                                                                        \
  ({                                                                                                                  \
    const uint32_t rex_load_ea_ = (uint32_t)(x);                                                                      \
    const uint8_t* const rex_record_ = rex::split::LoadRecord(rex_load_ea_);                                          \
    type rex_loaded_;                                                                                                 \
    if (__builtin_expect(rex_record_ != nullptr, 0)) {                                                                \
      __builtin_memcpy(&rex_loaded_, rex_record_, sizeof(type));                                                      \
      rex_loaded_ = swap(rex_loaded_);                                                                                \
    } else {                                                                                                          \
      rex_loaded_ = plain(rex_load_ea_);                                                                              \
    }                                                                                                                 \
    rex_loaded_;                                                                                                      \
  })
#define REX_LOAD_U8_R(x) REX_LOAD_RECORD_(x, uint8_t, , REX_LOAD_U8)
#define REX_LOAD_U16_R(x) REX_LOAD_RECORD_(x, uint16_t, __builtin_bswap16, REX_LOAD_U16)
#define REX_LOAD_U32_R(x) REX_LOAD_RECORD_(x, uint32_t, __builtin_bswap32, REX_LOAD_U32)
#define REX_LOAD_U64_R(x) REX_LOAD_RECORD_(x, uint64_t, __builtin_bswap64, REX_LOAD_U64)
#define REX_RECORD_STORES() using rex_split_where [[maybe_unused]] = rex::split::RecordToo
#define REX_RECORD_STORE_(ea, n, value)                                                                               \
  if constexpr (rex_split_where::kRecord) {                                                                           \
    if (rex::split::InDevice(ea)) {                                                                                   \
      const auto rex_value_ = (value);                                                                                \
      rex::split::StoreRecord<(n)>((ea), &rex_value_);                                                                \
      break;                                                                                                          \
    }                                                                                                                 \
  }
#define REX_DEVICE_STORE_(ea, plain)                                                                                  \
  if constexpr (rex_split_where::kDevice) {                                                                           \
    if (rex::split::InDevice(ea)) {                                                                                   \
      plain;                                                                                                          \
      rex::split::MarkDevice(ea);                                                                                     \
      break;                                                                                                          \
    }                                                                                                                 \
  }

#if defined(REX_SPLIT)
extern "C" {
// [ea, ea + bytes) of the second window, just written there, to the first one (private ranges only): for ranges, as they are.
void RexSplitThrough(uint8_t* base, uint32_t ea, uint32_t bytes) noexcept;
// A store of 1, 2, 4, 8 bytes (x15, as it lies in memory) or 16 (v16) on the second window: x16 the address, x17 the second base. It
// goes to the drawing's copy; and to the first window if the bytes there are still what the copy had: where the update has written
// since the split, its value is the later one in the game's order and stays. Keeps every other register but x13 and x14 (16: x12 too).
void RexSplitStore1(void);
void RexSplitStore2(void);
void RexSplitStore4(void);
void RexSplitStore8(void);
void RexSplitStore16(void);
}

extern "C" {
extern volatile uint32_t g_rex_split_waiter;  // the main thread's r13 while the drawing runs, else 0
void RexSplitJoin(void) noexcept;
}
// The main thread waits for the drawing before it does what the drawing does.
#define REX_SPLIT_JOIN()                                                                                              \
  do {                                                                                                                \
    if (__builtin_expect(g_rex_split_waiter != 0, 0) && ctx.r13.u32 == g_rex_split_waiter) RexSplitJoin();            \
  } while (0)

namespace rex::split {
// Ranges (memset, constant copies): as they are.
template <uint32_t N>
[[gnu::always_inline]] inline void Through(uint8_t* base, uint32_t ea) noexcept {
  if (__builtin_expect(Second(base), 0)) RexSplitThrough(base, ea, N);
}
template <uint32_t N>
[[gnu::always_inline]] inline void Store(uint8_t* base, uint32_t ea, uint64_t value) noexcept {
  register uint64_t v __asm__("x15") = value;
  register uint64_t a __asm__("x16") = ea;
  register uint8_t* b __asm__("x17") = base;
#define REX_SPLIT_CALL_(n) __asm__ __volatile__("bl RexSplitStore" #n : "+r"(v), "+r"(a), "+r"(b) : : "x13", "x14", "x30", "cc", "memory")
  if constexpr (N == 1) REX_SPLIT_CALL_(1);
  else if constexpr (N == 2) REX_SPLIT_CALL_(2);
  else if constexpr (N == 4) REX_SPLIT_CALL_(4);
  else REX_SPLIT_CALL_(8);
#undef REX_SPLIT_CALL_
}
template <typename V>
[[gnu::always_inline]] inline void Store16(uint8_t* base, uint32_t ea, V value) noexcept {
  static_assert(sizeof(V) == 16);
  typedef unsigned char Bytes __attribute__((vector_size(16)));
  Bytes bytes;
  __builtin_memcpy(&bytes, &value, 16);
  register Bytes v __asm__("v16") = bytes;
  register uint64_t a __asm__("x16") = ea;
  register uint8_t* b __asm__("x17") = base;
  __asm__ __volatile__("bl RexSplitStore16" : "+w"(v), "+r"(a), "+r"(b) : : "x12", "x13", "x14", "x30", "cc", "memory");
}
}  // namespace rex::split
// A guest store (outside the stack) in either window: `plain` is the store itself, `value` its bytes as they lie in memory.
#define REX_SPLIT_STORE(ea, n, value, plain)                                                                          \
  do {                                                                                                                \
    REX_RECORD_STORE_(ea, n, value)                                                                                   \
    REX_DEVICE_STORE_(ea, plain)                                                                                      \
    if (__builtin_expect(rex::split::Second(base), 0)) rex::split::Store<(n)>(base, (ea), (uint64_t)(value));         \
    else { plain; }                                                                                                   \
  } while (0)
#define REX_SPLIT_STORE16(ea, value, plain)                                                                           \
  do {                                                                                                                \
    REX_RECORD_STORE_(ea, 16, value)                                                                                  \
    REX_DEVICE_STORE_(ea, plain)                                                                                      \
    if (__builtin_expect(rex::split::Second(base), 0)) rex::split::Store16(base, (ea), (value));                      \
    else { plain; }                                                                                                   \
  } while (0)
#define REX_THROUGH(ea, n)                                                                                            \
  do {                                                                                                                \
    if constexpr (rex_split_where::kDevice) rex::split::MarkDevice((uint32_t)(ea), (n));                              \
    rex::split::Through<(n)>(base, (uint32_t)(ea));                                                                   \
  } while (0)
namespace rex::split {
// Around a kernel export: it works on the first window, and the pages its arguments point to count as written (what it stores there
// marks no card).
template <class Ctx>
struct Export {
  Export(Ctx& ctx, uint8_t* base) noexcept
      : cards(Real(base)),
        args{ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32, ctx.r9.u32, ctx.r10.u32} {}
  ~Export() {
    for (const uint32_t a : args)
      if (Private(a)) cards[a >> 12] = cards[(a >> 12) + 1] = 0;  // (the next page too: how far the export wrote is not known here)
  }
  uint8_t* cards;
  uint32_t args[8];
};
// The string functions write their text (args[0]) in the window they are called on: a drawing's to the other too.
template <class Ctx>
struct Text : Export<Ctx> {
  Text(Ctx& ctx, uint8_t* b, uint32_t width) noexcept : Export<Ctx>(ctx, b), base(b), char_bytes(width) {}
  ~Text() {
    if (!Second(base)) return;
    uint32_t n = 0;
    const uint8_t* s = base + this->args[0];
    while (n < 4096 && (s[n] || (char_bytes == 2 && s[n + 1]))) n += char_bytes;
    RexSplitThrough(base, this->args[0], n + char_bytes);
  }
  uint8_t* base;
  uint32_t char_bytes;
};
}  // namespace rex::split
#define REX_SPLIT_EXPORT() const rex::split::Export rex_split_export_(ctx, base)
#define REX_SPLIT_TEXT(width) const rex::split::Text rex_split_text_(ctx, base, (width))
// The first window's base, for interlocked words and the system's side.
#define REX_REAL_BASE(b) rex::split::Real(b)
// After an interlocked operation on the first window's word: the drawing's copy of it.
#define REX_SPLIT_REFRESH(ea, n)                                                                                      \
  do {                                                                                                                \
    if (__builtin_expect(rex::split::Second(base), 0))                                                                \
      std::memcpy(base + (uint32_t)(ea), rex::split::Real(base) + (uint32_t)(ea), (n));                               \
    if (rex::split::InDevice(ea)) rex::split::MarkDevice(ea);  /* (a count of references in the device) */              \
  } while (0)
#else
#define REX_THROUGH(ea, n)                                                                                            \
  do {                                                                                                                \
    if constexpr (rex_split_where::kDevice) rex::split::MarkDevice((uint32_t)(ea), (n));                              \
  } while (0)
#define REX_SPLIT_STORE(ea, n, value, plain) do { REX_RECORD_STORE_(ea, n, value) REX_DEVICE_STORE_(ea, plain) plain; } while (0)
#define REX_SPLIT_STORE16(ea, value, plain) do { REX_RECORD_STORE_(ea, 16, value) REX_DEVICE_STORE_(ea, plain) plain; } while (0)
#define REX_REAL_BASE(b) (b)
#define REX_SPLIT_REFRESH(ea, n) do { if (rex::split::InDevice(ea)) rex::split::MarkDevice(ea); } while (0)
#define REX_SPLIT_JOIN() ((void)0)
#define REX_SPLIT_EXPORT() ((void)0)
#define REX_SPLIT_TEXT(width) ((void)0)
#endif

namespace rex::split {
// A function of the game's that knows the device, while it runs.
struct DeviceFunction {
  explicit DeviceFunction(uint32_t r13) noexcept : own(Owner(r13)) {
    if (own) {
      if (g_any_unpaid) PayDevice();
      ++g_inside_device;
    }
  }
  ~DeviceFunction() {
    if (own) --g_inside_device;
  }
  DeviceFunction(const DeviceFunction&) = delete;
  const bool own;
};
}  // namespace rex::split
// At the beginning of the game's own functions that know the device (tools/split_stores.py).
#define REX_SPLIT_DEVICE() \
  REX_SPLIT_JOIN();        \
  const rex::split::DeviceFunction rex_device_function_(ctx.r13.u32)
