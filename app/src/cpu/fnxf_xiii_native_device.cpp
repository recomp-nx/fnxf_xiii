// fnxf_xiii (2027-01-01, from FNXF XIII-2): Direct3D's state setters replaced by our own (fnxf_xiii_native_device.h): the engine's, the interface's and the movie player's
// calls all come here. Each REX_FUNC in full, as the passes over the generated code look for hooks by their text.
#include "fnxf_xiii_pch.h"

#include <rex/hook.h>

#include "fnxf_xiii_native_device.h"

namespace {
using namespace fnxf_xiii::native_device;

struct Memory {
  uint8_t *base;
  uint32_t Read(uint32_t va) const { return REX_LOAD_U32(va); }
  void Write(uint32_t va, uint32_t v) { REX_STORE_U32_C(va, v); }  // (both windows and the store card: rex/ppc/split.h)
};
inline uint32_t A(const auto &r) { return r.u32; }
constexpr uint32_t kAniso[8] = {0, 0, 2, 2, 3, 3, 3, 4};  // the game's table, read-only data
}  // namespace

extern "C" REX_FUNC(sub_826C1A90) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1A90(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1AC0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1AC0(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1AF0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1AF0(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1B28) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1B28(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1BB8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1BB8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1C48) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1C48(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1CD8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1CD8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1D68) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1D68(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1DD8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1DD8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1E48) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1E48(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1EB8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1EB8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1F50) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1F50(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C1FB0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C1FB0(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C20E0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C20E0(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C21B8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C21B8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C21F8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C21F8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2228) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2228(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2260) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2260(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C22A0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C22A0(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C22D8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C22D8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2308) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2308(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2340) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2340(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2378) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2378(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C23A8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C23A8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C23D8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C23D8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2410) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2410(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2448) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2448(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2478) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2478(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2498) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2498(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C24B8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C24B8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C24D8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C24D8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C24F8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C24F8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2518) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2518(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2598) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2598(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2660) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2660(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2758) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2758(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2798) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2798(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C27D8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C27D8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2818) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2818(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2CC0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2CC0(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C2D10) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C2D10(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C3050) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C3050(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C3080) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C3080(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C31B8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C31B8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C31E8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C31E8(r, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C3330) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C3330(r, A(ctx.r4), A(ctx.r5), kAniso);
}
extern "C" REX_FUNC(sub_826C3430) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C3430(r, A(ctx.r4), A(ctx.r5));
}
extern "C" REX_FUNC(sub_826C34D8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C34D8(r, A(ctx.r4), A(ctx.r5), kAniso);
}
extern "C" REX_FUNC(sub_826C35D8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C35D8(r, A(ctx.r4), A(ctx.r5));
}
extern "C" REX_FUNC(sub_826C36D0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C36D0(r, A(ctx.r4), A(ctx.r5));
}
extern "C" REX_FUNC(sub_826C3778) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C3778(r, A(ctx.r4), A(ctx.r5), kAniso);
}
extern "C" REX_FUNC(sub_826C3898) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C3898(r, A(ctx.r4), A(ctx.r5));
}
extern "C" REX_FUNC(sub_826C3938) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  Set_826C3938(r, m, A(ctx.r4), A(ctx.r5));
}
extern "C" REX_FUNC(sub_826C39B8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  Set_826C39B8(r, m, A(ctx.r4), A(ctx.r5));
}
extern "C" REX_FUNC(sub_826C3D58) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  const uint32_t p = A(ctx.r4);
  Set_826C3D58(r, Rect{int32_t(m.Read(p)), int32_t(m.Read(p + 4)), int32_t(m.Read(p + 8)), int32_t(m.Read(p + 12))});
}
REX_EXTERN(__imp__sub_826C3E50);
extern "C" REX_FUNC(sub_826C3E50) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  if (!CanBind(r)) [[unlikely]]
    return __imp__sub_826C3E50(ctx, base);
  Memory m{base};
  Set_826C3E50(r, m, A(ctx.r4), A(ctx.r5), A(ctx.r6), A(ctx.r7), ctx.r8.u64);
}
REX_EXTERN(__imp__sub_826C3F70);
extern "C" REX_FUNC(sub_826C3F70) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  if (!CanBind(r)) [[unlikely]]
    return __imp__sub_826C3F70(ctx, base);
  Memory m{base};
  Set_826C3F70(r, m, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C4320) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  Set_826C4320(r, m, float(ctx.f1.f64), float(ctx.f2.f64), float(ctx.f3.f64), float(ctx.f4.f64), float(ctx.f5.f64), float(ctx.f6.f64));
}
extern "C" REX_FUNC(sub_826C4588) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  uint32_t v[6];
  for (uint32_t i = 0; i < 6; i++) v[i] = m.Read(A(ctx.r4) + i * 4);
  Set_826C4588(r, m, v);
}
extern "C" REX_FUNC(sub_826C4628) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  Set_826C4628(r, m, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C46B8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  Set_826C46B8(r, m, A(ctx.r4), A(ctx.r5));
}
extern "C" REX_FUNC(sub_826C4A08) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  Set_826C4A08(r, m, A(ctx.r4));
}
REX_EXTERN(__imp__sub_826C6DA8);
extern "C" REX_FUNC(sub_826C6DA8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  if (!CanBind(r)) [[unlikely]]
    return __imp__sub_826C6DA8(ctx, base);
  Memory m{base};
  Set_826C6DA8(r, m, A(ctx.r4), A(ctx.r5), ctx.r6.u64);
}
extern "C" REX_FUNC(sub_826C79F0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  Set_826C79F0(r, m, A(ctx.r4), A(ctx.r5), A(ctx.r6));
}
extern "C" REX_FUNC(sub_826C7A50) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Memory m{base};
  Set_826C7A50(r, m, A(ctx.r4), A(ctx.r5), A(ctx.r6));
}
REX_EXTERN(__imp__sub_826C7BD8);
extern "C" REX_FUNC(sub_826C7BD8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  if (!CanBind(r)) [[unlikely]]
    return __imp__sub_826C7BD8(ctx, base);
  Memory m{base};
  Set_826C7BD8(r, m, A(ctx.r4));
}
REX_EXTERN(__imp__sub_826C7DE0);
extern "C" REX_FUNC(sub_826C7DE0) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  if (!CanBind(r)) [[unlikely]]
    return __imp__sub_826C7DE0(ctx, base);
  Memory m{base};
  Set_826C7DE0(r, m, A(ctx.r4));
}
extern "C" REX_FUNC(sub_826C7FF8) {
  REX_SPLIT_JOIN();
  Record r(base + ctx.r3.u32, State(base + ctx.r3.u32, ctx.r3.u32));
  Set_826C7FF8(r, A(ctx.r4));
}
