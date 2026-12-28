// fnxf_xiii (2026-12-21, fnxf_xiii_native_memcpy): the hook of the game's sub_82984D70, its XMemCpy-style forward copy
// (fnxf_xiii_lr's native of 2026-12-06 for FF XIII). What it does: fnxf_xiii_native_memcpy.h.
//
// Proof (_claude/native_audio/test_memcpy.cpp, 2026-12-21): FF XIII's generated sub_82984D70 and its two callees (after
// the post-codegen passes, store cards on) and the native path on two guest memories filled alike, under qemu-aarch64:
// 0 to 19,999 bytes a call, source and destination at every byte offset of 256: the same memory (the 1 KB after the
// destination included), r3 and store cards.
//
// fnxf_xiii_native_memcpy off: the game's own function, as before. AArch64 (the Switch) only.
#include "fnxf_xiii_native_memcpy.h"
#include <atomic>
#include <rex/once.h>  // fnxf_xiii (2026-12-28, from mf2_nx)

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/system/xmemory.h>

REXCVAR_DEFINE_BOOL(fnxf_xiii_native_memcpy, true, "fnxf_xiii",
                    "The game's XMemCpy-style copy sub_82984D70 as memcpy (the same bytes; overlapping ranges are left "
                    "to the game's code)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if defined(__aarch64__)
REX_EXTERN(__imp__sub_82984D70);

extern "C" REX_FUNC(sub_82984D70) {
  namespace nm = fnxf_xiii::native_memcpy;
  static std::atomic<int8_t> on_once_{-1};  // fnxf_xiii (2026-12-28, from mf2_nx): rex/once.h, no guard
  const bool on = rex::OnceFlag(on_once_, [&] { return bool(REXCVAR_GET(fnxf_xiii_native_memcpy)); });
  nm::Call c;
  if (!on || !nm::Decode(ctx, base, c)) {
    __imp__sub_82984D70(ctx, base);
    return;
  }
  nm::Run(base, c);
  nm::MarkWrites(c, [base](uint32_t ea, uint32_t length) { rex::memory::MarkStoreCardsAt(base, ea, length); });
}
#endif  // __aarch64__
