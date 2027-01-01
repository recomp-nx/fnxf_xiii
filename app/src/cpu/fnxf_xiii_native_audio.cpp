// fnxf_xiii (2026-10-24): the game audio mixer's two state-variable filter loops (sub_829C7260, one channel, and
// sub_829C7178, interleaved channels) as native loops (fnxf_xiii_native_audio.h). The mixer's thread was 45-69% of a
// core in the 2026-10-24 profile (second battle); these two were a fifth of its samples, with the hottest single code
// line of the thread in the first.
//
// Since 2027-01-01 not the same bits any more, but far faster: the header says what they compute and how it was tested.
//
// fnxf_xiii_native_audio off: the game's own functions, as before. AArch64 (the Switch) only.
#include "fnxf_xiii_native_audio.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/xmemory.h>

#include <atomic>
REXCVAR_DECLARE(bool, log_diagnostics);  // fnxf_xiii (2026-10-25): sdk/src/system/xobject.cpp

REXCVAR_DEFINE_BOOL(fnxf_xiii_native_audio, true, "fnxf_xiii",
                    "The game audio mixer's two filter loops as native code instead of the recompiled ones (not the "
                    "same bits: differences far below a sample's last bit)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if defined(__aarch64__)

REX_EXTERN(__imp__sub_829C7260);
REX_EXTERN(__imp__sub_829C7178);

namespace {
std::atomic<bool> g_logged{false};
inline void LogOnce() {
  if (!g_logged.load(std::memory_order_relaxed) && !g_logged.exchange(true))
    if (REXCVAR_GET(log_diagnostics)) REXLOG_INFO("[audio] native: the mixer's filter loops (fnxf_xiii_native_audio)");
}
}  // namespace

extern "C" REX_FUNC(sub_829C7260) {
  if (!REXCVAR_GET(fnxf_xiii_native_audio)) {
    __imp__sub_829C7260(ctx, base);
    return;
  }
  LogOnce();
  fnxf_xiii::native_audio::FilterMono(ctx, base, [base](uint32_t ea, uint32_t bytes) { rex::memory::MarkStoreCardsAt(base, ea, bytes); });
}

extern "C" REX_FUNC(sub_829C7178) {
  if (!REXCVAR_GET(fnxf_xiii_native_audio)) {
    __imp__sub_829C7178(ctx, base);
    return;
  }
  LogOnce();
  fnxf_xiii::native_audio::FilterInterleaved(ctx, base, [base](uint32_t ea, uint32_t bytes) { rex::memory::MarkStoreCardsAt(base, ea, bytes); });
}

#endif  // __aarch64__
