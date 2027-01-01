// fnxf_xiii (2027-01-01): the hooks of fnxf_xiii_native_transforms.h: an object's place in the world. AArch64 (the Switch) only. No call site reads a
// register these functions of the game's leave behind but r3 (96 sites looked at: _claude/transforms_0101/after.py).
#if defined(__aarch64__)
#include "fnxf_xiii_native_transforms.h"

#include <rex/hook.h>

#include "fnxf_xiii_native_vmath.h"

REX_EXTERN(__imp__sub_8273A208);
REX_EXTERN(__imp__sub_827A79F0);

namespace nt = fnxf_xiii::native_transforms;
#define FNXF_LOAD [base](uint32_t ea) { return fnxf_xiii::native_vmath::Load(base, ea); }
#define FNXF_STORE [base](uint32_t ea, nt::V v) { fnxf_xiii::native_vmath::Store(base, ea, v); }
#define FNXF_BYTE [base](uint32_t ea) { return base[ea]; }

extern "C" REX_FUNC(sub_82296108) {  // (to, quaternion)
  const auto store = FNXF_STORE;
  ctx.fpscr.enableFlushMode();
  const uint32_t to = ctx.r3.u32;
  const nt::Rows r = nt::RotationToMatrix(fnxf_xiii::native_vmath::Load(base, ctx.r4.u32));
  store(to, r.r0);
  store(to + 16, r.r1);
  store(to + 32, r.r2);
  store(to + 48, nt::V{0, 0, 0, 1});
}
extern "C" REX_FUNC(sub_82295E28) {  // (to, matrix)
  const auto load = FNXF_LOAD;
  ctx.fpscr.enableFlushMode();
  const uint32_t m = ctx.r4.u32;
  fnxf_xiii::native_vmath::Store(base, ctx.r3.u32, nt::MatrixToRotation(load(m), load(m + 16), load(m + 32)));
}
extern "C" REX_FUNC(sub_8273A208) {  // (to, object): and its result
  const auto store = FNXF_STORE;
  ctx.fpscr.enableFlushMode();
  const uint32_t to = ctx.r3.u32;
  nt::Matrix m;
  if (!nt::LocalMatrix(ctx.r4.u32, m, FNXF_LOAD, FNXF_BYTE)) {
    __imp__sub_8273A208(ctx, base);
    return;
  }
  store(to, m.r0);
  store(to + 16, m.r1);
  store(to + 32, m.r2);
  store(to + 48, m.r3);
}
extern "C" REX_FUNC(sub_827A79F0) {  // (-, object, where to, parent)
  ctx.fpscr.enableFlushMode();
  if (!nt::WorldMatrix(ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, FNXF_LOAD, FNXF_STORE, FNXF_BYTE))
    __imp__sub_827A79F0(ctx, base);
}
#endif  // __aarch64__
