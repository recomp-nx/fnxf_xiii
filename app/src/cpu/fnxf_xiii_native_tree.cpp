// fnxf_xiii (2027-01-01): the hook of fnxf_xiii_native_tree.h: the physics' tree of boxes. AArch64 (the Switch) only.
#if defined(__aarch64__)
#include "fnxf_xiii_native_tree.h"

#include <rex/hook.h>
#include <rex/system/xmemory.h>

REX_EXTERN(__imp__sub_828B1520);  // (vector, where, how many, what): room for more nodes

extern "C" REX_FUNC(sub_828B18D0) {  // (tree, parent, first body, how many, keep what has not moved): the node's number
  const uint32_t tree = ctx.r3.u32, parent = ctx.r4.u32, first = ctx.r5.u32;
  const int32_t count = ctx.r6.s32;
  const bool keep = ctx.r7.u32 & 1;
  auto grow = [&] {
    const uint64_t sp = ctx.r1.u64;
    ctx.r1.u64 = sp - 288;
    ctx.r3.u64 = tree + 4;
    ctx.r4.u64 = fnxf_xiii::native_tree::U32(base + tree + 8);
    ctx.r5.u64 = 1;
    ctx.r6.u64 = ctx.r1.u32 + 80;
    __imp__sub_828B1520(ctx, base);
    ctx.r1.u64 = sp;
  };
  auto mark = [base](uint32_t ea, uint32_t bytes) { rex::memory::MarkStoreCardsAt(base, ea, bytes); };
  ctx.fpscr.enableFlushMode();
  fnxf_xiii::native_tree::Builder<decltype(grow), decltype(mark)> builder{base, tree, grow, mark};
  ctx.r3.u64 = builder.Build(parent, first, count, keep);
}
#endif  // __aarch64__
