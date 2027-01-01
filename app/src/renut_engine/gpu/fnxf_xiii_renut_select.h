// fnxf_xiii (2026-10-16): two renderers in one NRO. `fnxf_xiii_renderer` chooses at boot:
//   "native": fnxf_xiii's own native renderer (app/src/me), the default and the exact reference;
//   "renut":  Renut's Direct3D-level renderer (github.com/masterspike52/reNut, imported by tools/renut_gpu_import.py
//             into app/src/renut_engine/gpu), which runs N&B's Direct3D natively through plume: no PM4, no EDRAM tiles.
// Every hook of either renderer is always linked; each runs its renderer's code only when that renderer is chosen and
// the game's original function otherwise. At the addresses both hook (fnxf_xiii_shared_hooks.h) fnxf_xiii's hook calls
// Renut's side, renut_native_sub_X, when Renut's renderer is chosen.
#pragma once

#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/ppc.h>
#include <rex/ppc/split.h>

namespace fnxf_xiii::renut_gpu {

// fnxf_xiii_renderer == "renut", read once (the choice holds for the session). fnxf_xiii (2026-10-19): inline, a byte load
// after the first call (every Direct3D hook asks).
namespace detail {
extern int8_t g_active;  // 1 renut, -1 not, 0 not read yet
bool LatchActive();
}  // namespace detail
inline bool Active() {
  const int8_t a = detail::g_active;
  return a ? a > 0 : detail::LatchActive();
}

// fnxf_xiii (2026-10-28, fnxf_xiii_diag_hook_time): the time the game's threads spend in Renut's Direct3D hooks, per hook
// and in all (the outermost hook's only), reported every 10 s ([hooktime], HookTimeReport). Off: one byte load and a
// branch a call.
namespace detail {
extern int8_t g_hook_time;  // 1 on, -1 off, 0 not read yet
bool LatchHookTime();
extern thread_local uint32_t t_hook_depth;
}  // namespace detail
inline bool HookTimeOn() {
  const int8_t a = detail::g_hook_time;
  return a ? a > 0 : detail::LatchHookTime();
}
inline uint64_t HookTicks() {
#if defined(__aarch64__)
  uint64_t v;
  asm volatile("mrs %0, cntpct_el0" : "=r"(v));
  return v;
#else
  return 0;
#endif
}
struct HookStat {
  const char *name;
  std::atomic<uint64_t> ticks{0}, calls{0};
  HookStat *next = nullptr;
  explicit HookStat(const char *n);
};
struct HookTimer {
  HookStat *stat = nullptr;
  uint64_t start = 0;
  explicit HookTimer(HookStat *s) {  // fnxf_xiii (2026-12-16): null with fnxf_xiii_diag_hook_time off
    if (!s)
      return;
    stat = s;
    ++detail::t_hook_depth;
    start = HookTicks();
  }
  ~HookTimer() {
    if (!stat)
      return;
    const uint64_t ticks = HookTicks() - start;
    stat->ticks.fetch_add(ticks, std::memory_order_relaxed);
    stat->calls.fetch_add(1, std::memory_order_relaxed);
    if (--detail::t_hook_depth == 0)
      NoteOuterHookTicks(ticks);
  }
  static void NoteOuterHookTicks(uint64_t ticks);
};
// The report, every 10 s (render/draw.cpp calls it each frame; 'frames' is its frame counter).
void HookTimeReport(uint64_t frames);

}  // namespace fnxf_xiii::renut_gpu

// fnxf_xiii (2026-12-16): the hook's HookStat (a function-local static, registered by its constructor) only touched
// with fnxf_xiii_diag_hook_time on: its guard was a load-acquire (ldar) at every hook call, which the A57 holds until
// the core's earlier stores are out (fnxf_xiii_once.h). Off: one byte load and a branch, as said above.
#define FNXF_XIII_RENUT_HOOK_TIMER(name)                                                   \
  const ::fnxf_xiii::renut_gpu::HookTimer fnxf_xiii_hook_timer_(                           \
      ::fnxf_xiii::renut_gpu::HookTimeOn() ? &[]() -> ::fnxf_xiii::renut_gpu::HookStat & { \
        static ::fnxf_xiii::renut_gpu::HookStat fnxf_xiii_hook_stat_(name);                \
        return fnxf_xiii_hook_stat_;                                                       \
      }()                                                                                  \
                                     : nullptr)

// fnxf_xiii (2027-01-01, the split): a hook ("sub_826CB2E0") of a function of the D3D device: the main thread waits there for the
// drawing thread (rex/ppc/split.h), as in the game's own (tools/split_stores.py). Not where it only looks whether a fence is done.
namespace fnxf_xiii::renut_gpu {
consteval bool UsesDevice(const char *name) {
  uint32_t address = 0;
  for (int i = 4; name[i]; ++i)
    address = address * 16 + uint32_t(name[i] <= '9' ? name[i] - '0' : name[i] - 'A' + 10);
  return address >= 0x826C1A90u && address < 0x826DFC08u && address != 0x826CB170u && address != 0x826CE730u;
}
}  // namespace fnxf_xiii::renut_gpu

// Renut's hook at an address fnxf_xiii does not hook.
#define FNXF_XIII_RENUT_HOOK(subroutine, function)                                         \
  REX_EXTERN(__imp__##subroutine);                                                     \
  extern "C" REX_FUNC(subroutine) {                                                    \
    if (::fnxf_xiii::renut_gpu::Active()) {                                                \
      if constexpr (::fnxf_xiii::renut_gpu::UsesDevice(#subroutine)) REX_SPLIT_JOIN();     \
      FNXF_XIII_RENUT_HOOK_TIMER(#function);                                               \
      ::rex::ppc::HostToGuestFunction<function>(ctx, base);                            \
      return;                                                                          \
    }                                                                                  \
    __imp__##subroutine(ctx, base);                                                    \
  }

// Renut's hook at an address fnxf_xiii hooks too: its side only, for fnxf_xiii's hook to call.
#define FNXF_XIII_RENUT_HOOK_SHARED(subroutine, function)                                  \
  extern "C" void renut_native_##subroutine(PPCContext& ctx, uint8_t* base) {          \
    FNXF_XIII_RENUT_HOOK_TIMER(#function);                                                 \
    ::rex::ppc::HostToGuestFunction<function>(ctx, base);                              \
  }

// Renut's raw hooks (the body follows the macro, as after REX_HOOK_RAW).
#define FNXF_XIII_RENUT_HOOK_RAW(subroutine)                                               \
  REX_EXTERN(__imp__##subroutine);                                                     \
  static void fnxf_xiii_renut_raw_##subroutine(PPCContext& ctx, uint8_t* base);            \
  extern "C" REX_FUNC(subroutine) {                                                    \
    if (::fnxf_xiii::renut_gpu::Active()) {                                                \
      if constexpr (::fnxf_xiii::renut_gpu::UsesDevice(#subroutine)) REX_SPLIT_JOIN();     \
      FNXF_XIII_RENUT_HOOK_TIMER(#subroutine);                                             \
      fnxf_xiii_renut_raw_##subroutine(ctx, base);                                         \
      return;                                                                          \
    }                                                                                  \
    __imp__##subroutine(ctx, base);                                                    \
  }                                                                                    \
  static void fnxf_xiii_renut_raw_##subroutine([[maybe_unused]] PPCContext& __restrict ctx, uint8_t* base)

#define FNXF_XIII_RENUT_HOOK_RAW_SHARED(subroutine)                                        \
  static void fnxf_xiii_renut_raw_shared_##subroutine(PPCContext& ctx, uint8_t* base);     \
  extern "C" void renut_native_##subroutine(PPCContext& ctx, uint8_t* base) {           \
    FNXF_XIII_RENUT_HOOK_TIMER(#subroutine);                                               \
    fnxf_xiii_renut_raw_shared_##subroutine(ctx, base);                                    \
  }                                                                                    \
  static void fnxf_xiii_renut_raw_shared_##subroutine([[maybe_unused]] PPCContext& __restrict ctx, uint8_t* base)

// For fnxf_xiii's own renderer hooks, first thing in their body: with Renut's renderer chosen, Renut's side at a shared
// address (FNXF_XIII_RENUT_YIELD_SHARED) or the game's original (FNXF_XIII_RENUT_YIELD), and nothing of fnxf_xiii's renderer.
#define FNXF_XIII_RENUT_YIELD_SHARED(subroutine)                                           \
  if (::fnxf_xiii::renut_gpu::Active()) {                                                  \
    renut_native_##subroutine(ctx, base);                                              \
    return;                                                                            \
  }
#define FNXF_XIII_RENUT_YIELD(subroutine)                                                  \
  if (::fnxf_xiii::renut_gpu::Active()) {                                                  \
    __imp__##subroutine(ctx, base);                                                    \
    return;                                                                            \
  }
