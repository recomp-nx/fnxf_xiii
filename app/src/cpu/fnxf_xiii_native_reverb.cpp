// fnxf_xiii (2027-01-01): the hook of the game's reverb sub_829CA770 (fnxf_xiii_native_reverb.h). It makes the game's two calls that prepare the
// inputs (829C7AA0, 829C7538) as the game's code does, then runs the native loop instead of the game's. AArch64 (the Switch) only.
// Test: tests/fnxf_xiii/_claude/sound_0101/reverb, the recompiled function against this one under qemu-aarch64: 1,150,000 samples, 0 values of the
// state or the output differ, every page the game's code marks is marked.
#if defined(__aarch64__)
#include "fnxf_xiii_native_reverb.h"

#include <rex/hook.h>
#include <rex/system/xmemory.h>

REX_EXTERN(__imp__sub_829CA770);  // r3 state, r4 second input, r5 output, r6 first input, r7 samples, f1 how fast the wet part comes or goes
REX_EXTERN(__imp__sub_829C7AA0);  // r3 state + 8, r4 second input, r5 first input, r6 samples
REX_EXTERN(__imp__sub_829C7538);  // r3 state + 0x10024, r4 first input, r5 samples

extern "C" REX_FUNC(sub_829CA770) {
  const uint32_t state = ctx.r3.u32, in2 = ctx.r4.u32, out = ctx.r5.u32, in1 = ctx.r6.u32, n = ctx.r7.u32;
  if (!n || !fnxf_xiii::native_reverb::Fits(base + state)) {
    __imp__sub_829CA770(ctx, base);
    return;
  }
  const float step = float(ctx.f1.f64);
  const uint64_t sp = ctx.r1.u64;
  ctx.r1.u64 = sp - 544;
  ctx.r3.u64 = state + 8;
  ctx.r4.u64 = in2;
  ctx.r5.u64 = in1;
  ctx.r6.u64 = n;
  __imp__sub_829C7AA0(ctx, base);
  ctx.r3.u64 = state + 0x10024;
  ctx.r4.u64 = in1;
  ctx.r5.u64 = n;
  __imp__sub_829C7538(ctx, base);
  ctx.r1.u64 = sp;
  ctx.fpscr.disableFlushMode();
  fnxf_xiii::native_reverb::Run(base, state, in2, out, in1, n, step,
                                [base](uint32_t ea, uint32_t bytes) { rex::memory::MarkStoreCardsAt(base, ea, bytes); });
}
#endif  // __aarch64__
