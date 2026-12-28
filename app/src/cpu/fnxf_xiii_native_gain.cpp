// fnxf_xiii (2026-12-21, fnxf_xiii_native_gain): the hook of the game's sub_829C0DB0, the audio mixer's its per-channel gain (1, 2 or 4 interleaved channels)
// (fnxf_xiii_lr's native of 2026-12-06 for FF XIII). What it does: fnxf_xiii_native_gain.h. The memtrace review of
// 2026-12-21 (_claude/memtrace_review_1221): the audio mixer's thread is FF XIII's second busiest after the main one.
//
// Proof (_claude/native_audio/test_gain.cpp, 2026-12-21): FF XIII's generated sub_829C0DB0 (after the post-codegen passes,
// store cards on) and the native path on two guest memories filled alike under qemu-aarch64, ordinary and special
// floats: the output, the memory around it and every store card the same.
//
// fnxf_xiii_native_gain off: the game's own function, as before. AArch64 (the Switch) only.
#include "fnxf_xiii_native_gain.h"
#include <atomic>
#include <rex/once.h>  // fnxf_xiii (2026-12-28, from mf2_nx)

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/system/xmemory.h>

REXCVAR_DEFINE_BOOL(fnxf_xiii_native_gain, true, "fnxf_xiii", "The game audio mixer's per-channel gain sub_829C0DB0 as a native NEON loop (the same bits)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if defined(__aarch64__)
REX_EXTERN(__imp__sub_829C0DB0);

extern "C" REX_FUNC(sub_829C0DB0) {
  namespace ng = fnxf_xiii::native_gain;
  static std::atomic<int8_t> on_once_{-1};  // fnxf_xiii (2026-12-28, from mf2_nx): rex/once.h, no guard
  const bool on = rex::OnceFlag(on_once_, [&] { return bool(REXCVAR_GET(fnxf_xiii_native_gain)); });
  ng::Call c;
  if (!on || !ng::Decode(ctx, base, c)) {
    __imp__sub_829C0DB0(ctx, base);
    return;
  }
  ng::Run(base, c);
  ng::MarkWrites(c, [base](uint32_t ea, uint32_t length) { rex::memory::MarkStoreCardsAt(base, ea, length); });
}
#endif  // __aarch64__
