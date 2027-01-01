// fnxf_xiii (2027-01-01, from FNXF XIII-2): the engine's per-draw state calls as native code (fnxf_xiii_native_draw_state.h). Each REX_FUNC in full, as
// the passes over the generated code look for hooks by their text.
#include "fnxf_xiii_pch.h"

#include <rex/hook.h>

#include "fnxf_xiii_native_draw_material.h"
#include "fnxf_xiii_native_draw_params.h"
#include "fnxf_xiii_native_draw_state.h"
#include "fnxf_xiii_native_draw_transforms.h"

REX_EXTERN(__imp__sub_823DC388);
REX_EXTERN(__imp__sub_826C7840);
REX_EXTERN(__imp__sub_826C7918);
REX_EXTERN(__imp__sub_827B15E0);
REX_EXTERN(__imp__sub_823DC940);
REX_EXTERN(__imp__sub_823DBCB0);
REX_EXTERN(__imp__sub_8277FF48);
REX_EXTERN(__imp__sub_8277F1A0);
REX_EXTERN(__imp__sub_8277FB68);
REX_EXTERN(__imp__sub_8278BDA8);
REX_EXTERN(__imp__sub_82780490);
REX_EXTERN(__imp__sub_82783560);
REX_EXTERN(sub_82780490);

namespace {
namespace nd = fnxf_xiii::native_device;
namespace nds = fnxf_xiii::native_draw_state;
namespace ndp = fnxf_xiii::native_draw_params;
namespace ndm = fnxf_xiii::native_draw_material;

struct Memory {
  uint8_t *base;
  uint32_t Read(uint32_t va) const { return REX_LOAD_U32(va); }
  uint32_t Read8(uint32_t va) const { return REX_LOAD_U8(va); }
  void Write(uint32_t va, uint32_t v) { REX_STORE_U32_C(va, v); }  // (both windows and the store card: rex/ppc/split.h)
  // What is there already is not written again: no page to copy for the next split.
  void Set(uint32_t va, uint32_t v) {
    if (REX_LOAD_U32(va) != v) REX_STORE_U32_C(va, v);
  }
  void Set8(uint32_t va, uint32_t v) {
    if (REX_LOAD_U8(va) != v) REX_STORE_U8_C(va, uint8_t(v));
  }
  const uint8_t *Bytes(uint32_t va) const { return base + va; }
};
// The device the engine draws with.
struct Device {
  Memory m;
  const uint32_t va;
  nd::Record r;
  explicit Device(uint8_t *base) : m{base}, va(REX_LOAD_U32(nds::kDevice)), r(base + va, nd::State(base + va, va)) {}
};
}  // namespace

extern "C" REX_FUNC(sub_823DC388) {
  REX_SPLIT_JOIN();
  {
    Device d(base);
    if (nd::CanBind(d.r)) [[likely]] {
      nds::VertexStreams(d.r, d.m, ctx.r3.u32);
      return;
    }
  }
  __imp__sub_823DC388(ctx, base);
}
extern "C" REX_FUNC(sub_82466728) {
  REX_SPLIT_JOIN();
  Device d(base);
  nds::SamplerFilter(d.r, d.m, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32);
}
extern "C" REX_FUNC(sub_82466610) {
  REX_SPLIT_JOIN();
  Device d(base);
  nds::SamplerAddress(d.r, d.m, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
}
extern "C" REX_FUNC(sub_827D2CD0) {
  REX_SPLIT_JOIN();
  Device d(base);
  nds::SamplerAddressKept(d.r, d.m, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32);
}
extern "C" REX_FUNC(sub_821F1510) {
  REX_SPLIT_JOIN();
  Device d(base);
  nds::BlendOps(d.r, d.m, ctx.r3.u32);
}
extern "C" REX_FUNC(sub_821F1488) {
  REX_SPLIT_JOIN();
  Device d(base);
  nds::BlendFactors(d.r, d.m, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
}
// D3DDevice_SetVertexShaderConstantF and its pixel shader's twin (r3 the device, r4 the first register, r5 the values, r6 how many, r7 the groups' bits).
#define FNXF_XIII_CONSTANTS(addr, pixel)                                                                                         \
  {                                                                                                                              \
    REX_SPLIT_JOIN();                                                                                                            \
    const uint32_t reg = ctx.r4.u32, count = ctx.r6.u32;                                                                         \
    if (reg < 256 && count <= 256 - reg && ctx.r7.u64 == nd::GroupsOf(reg, count)) [[likely]] {                                  \
      nd::Record r(base + ctx.r3.u32, nd::State(base + ctx.r3.u32, ctx.r3.u32));                                                 \
      if (nd::CanBind(r)) [[likely]] {                                                                                           \
        ndp::Constants(r, pixel, reg, base + ctx.r5.u32, count);                                                                 \
        return;                                                                                                                  \
      }                                                                                                                          \
    }                                                                                                                            \
    __imp__sub_##addr(ctx, base);                                                                                                \
  }
extern "C" REX_FUNC(sub_826C7840) FNXF_XIII_CONSTANTS(826C7840, false)
extern "C" REX_FUNC(sub_826C7918) FNXF_XIII_CONSTANTS(826C7918, true)
// One parameter of a shader (r3 the shader, r4 the handle, r5 the value's address; the matrix: r3 the shader + 8).
extern "C" REX_FUNC(sub_827B15E0) {
  REX_SPLIT_JOIN();
  Device d(base);
  ndp::Parameter(d.r, d.m, false, ctx.r3.u32, ctx.r4.u32, base + (ctx.r5.u32 & ~15u));
}
extern "C" REX_FUNC(sub_823DC940) {
  REX_SPLIT_JOIN();
  Device d(base);
  ndp::Parameter(d.r, d.m, true, ctx.r3.u32, ctx.r4.u32, base + (ctx.r5.u32 & ~15u));
}
extern "C" REX_FUNC(sub_823DBCB0) {
  REX_SPLIT_JOIN();
  Device d(base);
  ndp::VertexMatrix(d.r, d.m, ctx.r3.u32 - 8, ctx.r4.u32, ctx.r5.u32);
}
extern "C" REX_FUNC(sub_8277FF48) {
  REX_SPLIT_JOIN();
  const uint32_t t = ctx.r3.u32, material = ctx.r4.u32, sp = ctx.r1.u32;
  Device d(base);
  if (!ndp::OwnClasses(d.m)) [[unlikely]] {
    __imp__sub_8277FF48(ctx, base);
    return;
  }
  ctx.r1.u32 = sp - 176;  // (the game's frame: the functions called write below it)
  ndp::MaterialConstants(d.r, d.m, t, [&](int part) {
    const auto any = [&](std::initializer_list<uint32_t> fields) {
      uint32_t v = 0;
      for (const uint32_t f : fields) v |= REX_LOAD_U32(t + f);
      return v != 0;
    };
    if (part == 0 ? !any({92, 104, 124, 160}) : !any({80, 84, 88, 164}))
      return;  // (nothing in them to do)
    ctx.r3.u64 = t;
    ctx.r4.u64 = material;
    (part == 0 ? __imp__sub_8277F1A0 : __imp__sub_8277FB68)(ctx, base);
  });
  ctx.r1.u32 = sp;
}
extern "C" REX_FUNC(sub_82780490) {
  REX_SPLIT_JOIN();
  Memory m{base};
  const uint32_t sp = ctx.r1.u32;
  ctx.r1.u32 = sp - 256;
  const bool done = fnxf_xiii::native_draw_transforms::Transforms(ctx, base, m);
  ctx.r1.u32 = sp;
  if (!done)
    __imp__sub_82780490(ctx, base);
}
extern "C" REX_FUNC(sub_82783560) {
  REX_SPLIT_JOIN();
  const uint32_t material = ctx.r3.u32, sp = ctx.r1.u32;
  {
    Device d(base);
    if (!ndm::OwnClasses(d.m) || REX_LOAD_U32(ndm::kState + 104) || !nd::CanBind(d.r)) [[unlikely]] {
      __imp__sub_82783560(ctx, base);
      return;
    }
  }
  ctx.r1.u32 = sp - 112;
  ctx.r6.u64 = ctx.r5.u64;
  ctx.r5.u64 = material;
  ctx.r3.u64 = REX_LOAD_U32(material + 48);
  sub_82780490(ctx, base);
  Device d(base);
  ndm::Textures(d.r, d.m, material, [&](uint32_t entry) {
    ctx.r3.u64 = entry;
    ctx.r4.u64 = material;
    __imp__sub_8278BDA8(ctx, base);
  });
  ndm::Setter<Memory>{d.r, d.m}.All(material, REX_LOAD_U32(ndm::kDrawFlags));
  ctx.r1.u32 = sp;
}
