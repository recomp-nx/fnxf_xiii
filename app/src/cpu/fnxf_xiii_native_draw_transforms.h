// fnxf_xiii (2027-01-01, from FNXF XIII-2): sub_82780490 with sub_827800B0, sub_82226FB0 and sub_823C8788: a draw's shaders, its transforms and its
// material's constants, straight into the state the renderer takes. The engine makes each matrix on its stack and sends it through a function table and
// Direct3D's setter, one after the other; here registers 0 to 15 (the world matrix, its inverse transposed, world times view and projection, world
// times view) are made and written at once. The same values: the operations are the recompiled code's, in its order.
//
// Guest addresses are written 0x8278'0490u: tools/direct_calls.py takes any 8-digit 82 number in app/src's code for a hooked function's name.
#pragma once

#include <cstdint>
#include <cstring>

#include "fnxf_xiii_native_draw_material.h"
#include "fnxf_xiii_native_draw_params.h"
#include "fnxf_xiii_native_vmath.h"

REX_EXTERN(__imp__sub_82781A00);
REX_EXTERN(__imp__sub_8277FD90);
REX_EXTERN(sub_8277FF48);

namespace fnxf_xiii::native_draw_transforms {

namespace nd = fnxf_xiii::native_device;
namespace ndp = fnxf_xiii::native_draw_params;

using F4 = simde__m128;  // element k of the game's vector is lane 3 - k

constexpr uint32_t kShaders = 0x82C0'BDF0u;  // the vertex and the pixel shader set last; + 104: shaders forced on every draw (then the game's code)
constexpr uint32_t kView = 0x82A9'8AF0u;     // the view, + 64 the projection, + 128 the view's inverse, + 192 both, + 264 what is out of date

inline F4 Load(const uint8_t *base, uint32_t ea) {
  return simde_mm_castsi128_ps(REX_BSWAP128(simde_mm_load_si128(reinterpret_cast<const simde__m128i *>(base + (ea & ~15u)))));
}
inline void Keep(uint8_t *to, F4 v) { simde_mm_storeu_si128(reinterpret_cast<simde__m128i *>(to), REX_BSWAP128(simde_mm_castps_si128(v))); }
template <int k> inline F4 Splat(F4 v) { return simde_mm_shuffle_ps(v, v, (3 - k) * 0x55); }
// The elements a, b, c (and w) of a vector.
template <int a, int b, int c, int d> inline F4 Take(F4 v) {
  return simde_mm_shuffle_ps(v, v, SIMDE_MM_SHUFFLE(3 - a, 3 - b, 3 - c, 3 - d));
}
inline F4 Yzx(F4 v) { return Take<1, 2, 0, 3>(v); }
inline F4 Zxy(F4 v) { return Take<2, 0, 1, 3>(v); }
inline F4 High(F4 a, F4 b) { return simde_mm_unpackhi_ps(b, a); }  // vmrghw
inline F4 Low(F4 a, F4 b) { return simde_mm_unpacklo_ps(b, a); }   // vmrglw
inline F4 WithW(F4 v, F4 w) { return simde_mm_blend_ps(v, w, 1); }

inline F4 Second(F4 v, F4 from) { return simde_mm_blend_ps(v, from, 4); }  // the second element taken from another

struct Registers {
  alignas(16) uint8_t bytes[20 * 16];
  uint8_t *At(uint32_t reg) { return bytes + reg * 16; }
};

// The inverse of an affine matrix (sub_823C8788), transposed as the draw wants it.
inline void InverseTransposed(const uint8_t *base, uint32_t world, uint8_t *to) {
  using namespace rex::ppc;
  const F4 r0 = Load(base, world), r1 = Load(base, world + 16), r2 = Load(base, world + 32), zero = simde_mm_setzero_ps();
  const F4 a = Yzx(r0), b = Zxy(r1), c = Zxy(r0), d = Yzx(r1);
  const F4 c5 = vmx_nmsub_ps(c, d, simde_mm_mul_ps(a, b));
  const F4 det = vmx_dot3_ps(c5, r2);
  const F4 e = Zxy(r2), f = Yzx(r2);
  const F4 c4 = vmx_nmsub_ps(b, f, simde_mm_mul_ps(d, e));
  const F4 c0 = vmx_nmsub_ps(e, a, simde_mm_mul_ps(f, c));
  const F4 high = High(c4, c5), low = Low(c4, c5);
  const F4 x = High(high, c0);
  // (their last elements are not used)
  const F4 y = Second((Take<2, 2, 3, 0>(high)), Splat<1>(c0)), z = Second((Take<0, 0, 1, 0>(low)), Splat<2>(c0));
  const F4 r3 = simde_mm_castsi128_ps(simde_mm_xor_si128(simde_mm_castps_si128(Load(base, world + 48)), simde_mm_set1_epi32(int(0x80000000u))));
  const F4 moved = vmx_madd_ps(z, Splat<2>(r3), vmx_madd_ps(y, Splat<1>(r3), simde_mm_mul_ps(x, Splat<0>(r3))));
  const F4 one = simde_mm_set1_ps(1.0f);
  const F4 guess = vmx_re_ps(det);
  const F4 better = vmx_madd_ps(guess, vmx_nmsub_ps(det, guess, one), guess);
  const F4 best = vmx_madd_ps(better, vmx_nmsub_ps(det, better, one), better);
  const F4 inverse = simde_mm_blendv_ps(guess, best, simde_mm_cmpeq_ps(better, better));
  const F4 o0 = WithW(simde_mm_mul_ps(x, inverse), zero), o1 = WithW(simde_mm_mul_ps(y, inverse), zero);
  const F4 o2 = WithW(simde_mm_mul_ps(z, inverse), zero), o3 = WithW(simde_mm_mul_ps(moved, inverse), one);
  const F4 p = High(o0, o2), q = Low(o0, o2), r = High(o1, o3), s = Low(o1, o3);
  Keep(to, High(p, r)), Keep(to + 16, Low(p, r)), Keep(to + 32, High(q, s)), Keep(to + 48, Low(q, s));
}

// r3 the material's template, r4 the world matrix, r5 the material, r6 a box or 0. False: not one for here (nothing done).
template <typename M> inline bool Transforms(PPCContext &ctx, uint8_t *base, M &m) {
  const uint32_t t = ctx.r3.u32, world = ctx.r4.u32, material = ctx.r5.u32, box = ctx.r6.u32;
  if (!REX_LOAD_U32(t + 128))
    return true;
  if (REX_LOAD_U32(kShaders + 104) || !native_draw_material::OwnClasses(m) || !ndp::OwnClasses(m)) [[unlikely]]
    return false;
  const uint32_t device = REX_LOAD_U32(native_draw_state::kDevice);
  if (!REX_LOAD_U32(device + 0x2A9C)) [[unlikely]]  // (a command buffer being made)
    return false;
  const uint32_t vertex_shader = REX_LOAD_U32(t + 128), pixel_shader = REX_LOAD_U32(t + 132);
  if (REX_LOAD_U32(kShaders) != vertex_shader || REX_LOAD_U32(kShaders + 4) != pixel_shader) {
    ctx.r3.u64 = kShaders;
    ctx.r4.u64 = t;
    __imp__sub_82781A00(ctx, base);
  }
  {
    nd::Record r(base + device, nd::State(base + device, device));
    if (REX_LOAD_U32(t + 112)) {  // register 20 and the first bool constant, from a byte of the material
      const int32_t own = int8_t(REX_LOAD_U8(t + 78));
      alignas(16) uint8_t bytes[16] = {};
      Keep(bytes, simde_mm_set_ps(float(own), 0.0f, 0.0f, 0.0f));
      ndp::Constants(r, false, 20, bytes, 1);
      nd::Put(r.W(0x2780), uint32_t(own) & 1, 0, 1);
      r.marks[2] |= 1ull << 56;
    }
    ctx.fpscr.enableFlushMode();
    for (uint32_t half = 0; half < 2; ++half) {  // half of the box's size and its middle, or the material's own
      if (!REX_LOAD_U32(t + 116 + half * 4))
        continue;
      F4 v = simde_mm_set1_ps(half ? 0.0f : 1.0f);
      if (const uint32_t own = REX_LOAD_U32(t + 168 + half * 4)) {
        v = Load(base, own);
      } else if (box) {
        const F4 least = Load(base, box), most = Load(base, box + 16), zero = simde_mm_setzero_ps();
        const F4 middle = simde_mm_set1_ps(0.5f), size = simde_mm_sub_ps(most, least);
        if (!simde_mm_movemask_ps(simde_mm_cmpgt_ps(zero, WithW(size, zero))))  // (not an empty one)
          v = half ? simde_mm_mul_ps(simde_mm_add_ps(least, most), middle)
                   : simde_mm_mul_ps(simde_mm_mul_ps(size, middle), Splat<3>(most));  // (its last element: the scale of packed positions)
      }
      alignas(16) uint8_t bytes[16];
      Keep(bytes, WithW(v, simde_mm_set1_ps(1.0f)));
      ndp::Constants(r, false, 169 + half, bytes, 1);
    }
    if (const uint32_t handle = REX_LOAD_U32(t + 108)) {
      alignas(16) uint8_t bytes[16];
      Keep(bytes, simde_mm_set1_ps(1.0f));
      ndp::Parameter(r, m, false, vertex_shader, handle, bytes);
    }

    // The transforms.
    Registers reg;
    const auto from = [base](uint32_t ea) { return native_vmath::Load(base, ea); };
    const auto times = [&](uint32_t to, uint32_t b) {
      uint8_t *const at = reg.At(to);
      ctx.r3.u64 = 0, ctx.r4.u64 = b, ctx.r5.u64 = world;
      native_vmath::MatrixMultiplyWith(ctx, from, from, [at](uint32_t offset, native_vmath::V v) {
        vst1q_u8(at + offset, vrev32q_u8(vreinterpretq_u8_f32(v)));
      });
    };
    const auto current = [&](uint32_t bit) { REX_STORE_U8_C(kView + 264, uint8_t(REX_LOAD_U8(kView + 264) & ~bit)); };
    if (REX_LOAD_U8(kView + 264) & 4) {  // sub_82763FE0
      ctx.r3.u64 = kView + 192, ctx.r4.u64 = kView + 64, ctx.r5.u64 = kView;
      native_vmath::MatrixMultiply(ctx, base);
      current(4);
    }
    for (uint32_t k = 0; k < 4; ++k) std::memcpy(reg.At(k), base + ((world + k * 16) & ~15u), 16);
    InverseTransposed(base, world, reg.At(4));
    times(8, kView + 192);
    times(12, kView);
    uint32_t count = 16;
    if (REX_LOAD_U8(kView + 264) & 8) {  // the view's inverse, for the first draw with it
      ctx.r3.u64 = kView;
      __imp__sub_8277FD90(ctx, base);
      std::memcpy(reg.At(16), base + ctx.r3.u32, 64);
      current(8);
      count = 20;
    }
    ndp::Constants(r, false, 0, reg.bytes, count);
    if (REX_LOAD_U8(kView + 264) & 16) {  // the projection
      ndp::Constants(r, false, 165, base + kView + 64, 4);
      current(16);
    }
    if (const uint32_t handles = REX_LOAD_U32(t + 152))  // three columns of world times view
      for (uint32_t k = 0; k < 3; ++k) ndp::Parameter(r, m, true, pixel_shader, REX_LOAD_U32(handles + k * 4), reg.At(12 + k));
    if (const uint32_t handles = REX_LOAD_U32(t + 156))  // view and projection
      for (uint32_t k = 0; k < 4; ++k) ndp::Parameter(r, m, true, pixel_shader, REX_LOAD_U32(handles + k * 4), base + kView + 192 + k * 16);
  }
  ctx.r3.u64 = t;
  ctx.r4.u64 = material;
  sub_8277FF48(ctx, base);
  return true;
}

}  // namespace fnxf_xiii::native_draw_transforms
