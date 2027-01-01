// fnxf_xiii (2026-12-21): the effect workers' key-track walk (sub_827720F0, with its helpers) as native code:
// fnxf_xiii_native_effect_tracks.h, which says what it does and how it was checked. In the memtrace census of
// 2026-12-21 it was 7.4 % of the effect workers' modelled memory cost (fnxf_xiii_lr's sub_82C76D00, the same function,
// was their hottest in LR's census).
//
// fnxf_xiii_native_effect_tracks off: the generated function, as before. AArch64 (the Switch) only.
#include "fnxf_xiii_pch.h"
#include <atomic>
#include <rex/once.h>  // fnxf_xiii (2026-12-28, from mf2_nx)

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>


REXCVAR_DECLARE(bool, log_diagnostics);  // sdk/src/system/xobject.cpp

REXCVAR_DEFINE_BOOL(fnxf_xiii_native_effect_tracks, true, "fnxf_xiii",
                    "The effect workers' key-track walk as native code instead of the recompiled one (the same "
                    "results)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if defined(__aarch64__)

REX_EXTERN(__imp__sub_827720F0);

#include "fnxf_xiii_native_effect_tracks.h"

namespace {
std::atomic<bool> g_logged{false};
}  // namespace

extern "C" REX_FUNC(sub_827720F0) {
  static std::atomic<int8_t> on_once_{-1};  // fnxf_xiii (2026-12-28, from mf2_nx): rex/once.h, no guard
  const bool on = rex::OnceFlag(on_once_, [&] { return bool(REXCVAR_GET(fnxf_xiii_native_effect_tracks)); });
  if (!on) {
    __imp__sub_827720F0(ctx, base);
    return;
  }
  if (!g_logged.load(std::memory_order_relaxed) && !g_logged.exchange(true))
    if (REXCVAR_GET(log_diagnostics))
      REXLOG_INFO("[effects] native: the effect workers' key-track walk (fnxf_xiii_native_effect_tracks)");
  fnxf_xiii::native_effect_tracks::Run(ctx, base);
}

#endif  // __aarch64__
