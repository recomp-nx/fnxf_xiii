// fnxf_xiii (2027-01-01): how the game places an object in the world, as native code. On the Archylte Steppe these run for every object at every frame,
// on the main thread and the job workers, 4.7 ms of processor time a frame together.
//   RotationToMatrix   sub_82296108: a quaternion as the rows of a matrix
//   MatrixToRotation   sub_82295E28: and back
//   LocalMatrix        sub_8273A208: an object's own matrix, made anew from its two rotations when they have changed
//   WorldMatrix        sub_827A79F0: with its parent's rotation, scale and place
// The results between the steps stay in registers (the game's code hands them over on its stack). The square root's reciprocal: the processor's estimate and two
// steps, where the game's code has the PowerPC's estimate (a table here) and one: as near to the true value, not the same last bits. Everything else
// gives the same bits. Loads and stores in the game's order: an output may lie over an input.
// Test: tests/fnxf_xiii/_claude/transforms_0101.
#pragma once

#if defined(__aarch64__)

#include <arm_neon.h>

#include <cstdint>

namespace fnxf_xiii::native_transforms {

using V = float32x4_t;  // the guest's element k in lane k

// x y z w -> y z x w, and -> z x y w
inline V Turn(V v, uint8x16_t by) { return vreinterpretq_f32_u8(vqtbl1q_u8(vreinterpretq_u8_f32(v), by)); }
inline V Yzxw(V v) { return Turn(v, uint8x16_t{4, 5, 6, 7, 8, 9, 10, 11, 0, 1, 2, 3, 12, 13, 14, 15}); }
inline V Zxyw(V v) { return Turn(v, uint8x16_t{8, 9, 10, 11, 0, 1, 2, 3, 4, 5, 6, 7, 12, 13, 14, 15}); }
struct Rows { V r0, r1, r2; };

[[gnu::always_inline]] inline Rows RotationToMatrix(V q) {
  const V two = vaddq_f32(q, q), yzx = Yzxw(q), zxy = Zxyw(q), yzx2 = Yzxw(two), zxy2 = Zxyw(two);
  const V less = vfmsq_laneq_f32(vmulq_f32(yzx, two), zxy2, q, 3);               // xy - zw, yz - xw, zx - yw (twice each)
  const V more = vfmaq_f32(vmulq_laneq_f32(yzx2, q, 3), zxy, two);               // xz + yw, xy + zw, yz + xw
  const V own = vfmsq_f32(vfmsq_f32(vdupq_n_f32(1.0f), yzx, yzx2), zxy, zxy2);   // 1 - yy - zz, 1 - zz - xx, 1 - xx - yy
  const V none = vdupq_n_f32(0);
  // (own.x, more.y, less.z), (less.x, own.y, more.z), (more.x, less.y, own.z), 0 at the end of each
  const V a = vcopyq_laneq_f32(own, 1, more, 1), b = vcopyq_laneq_f32(own, 0, less, 0), c = vcopyq_laneq_f32(own, 0, more, 0);
  return {vcopyq_laneq_f32(vcopyq_laneq_f32(a, 2, less, 2), 3, none, 0), vcopyq_laneq_f32(vcopyq_laneq_f32(b, 2, more, 2), 3, none, 0),
          vcopyq_laneq_f32(vcopyq_laneq_f32(c, 1, less, 1), 3, none, 0)};
}

[[gnu::always_inline]] inline V MatrixToRotation(V r0, V r1, V r2) {
  // m00 m11 m22 m00 and the same turned by one and two
  const V d0 = vcopyq_laneq_f32(vcopyq_laneq_f32(vcopyq_laneq_f32(r0, 1, r1, 1), 2, r2, 2), 3, r0, 0);
  const V d1 = vextq_f32(d0, d0, 1);
  const V a = vcopyq_laneq_f32(d1, 2, d0, 0), d1m = vcopyq_laneq_f32(a, 3, d0, 1);                          // m11 m22 m00 m11
  const V d2 = vcopyq_laneq_f32(vcopyq_laneq_f32(vextq_f32(d0, d0, 2), 1, d0, 0), 2, d0, 1);                 // m22 m00 m11 (m11)
  const V d2m = vcopyq_laneq_f32(d2, 3, d0, 2);                                                             // m22 m00 m11 m22
  // m12 m20 m01 and m21 m02 m10
  const V up = vcopyq_laneq_f32(vcopyq_laneq_f32(vdupq_laneq_f32(r1, 2), 1, r2, 0), 2, r0, 1);
  const V down = vcopyq_laneq_f32(vcopyq_laneq_f32(vdupq_laneq_f32(r2, 1), 1, r0, 2), 2, r1, 0);
  const V minus = vsubq_f32(up, down), plus = vaddq_f32(up, down);
  const V trace = vaddq_f32(vaddq_f32(d0, d1m), d2m);
  // the squares' measures: of x, y, z; of w in the last lane
  const V of = vaddq_f32(vcopyq_laneq_f32(vsubq_f32(vsubq_f32(d0, d1m), d2m), 3, trace, 3), vdupq_n_f32(1.0f));
  // which one is worked with: w where the trace is above 0, else z where m22 is above both others, else y where m11 is above m00, else x
  const V m00 = vdupq_laneq_f32(r0, 0), m11 = vdupq_laneq_f32(r1, 1), m22 = vdupq_laneq_f32(r2, 2);
  const uint32x4_t is_y = vcgtq_f32(m11, m00), is_z = vandq_u32(vcgtq_f32(m22, m00), vcgtq_f32(m22, m11));
  const uint32x4_t is_w = vcgtq_f32(vdupq_laneq_f32(trace, 0), vdupq_n_f32(0));
  const V nx = vcopyq_laneq_f32(vcopyq_laneq_f32(vcopyq_laneq_f32(vcopyq_laneq_f32(of, 1, plus, 2), 2, plus, 1), 3, minus, 0), 0, of, 0);
  const V ny = vcopyq_laneq_f32(vcopyq_laneq_f32(vcopyq_laneq_f32(of, 0, plus, 2), 2, plus, 0), 3, minus, 1);
  const V nz = vcopyq_laneq_f32(vcopyq_laneq_f32(vcopyq_laneq_f32(of, 0, plus, 1), 1, plus, 0), 3, minus, 2);
  const V nw = vcopyq_laneq_f32(minus, 3, of, 3);
  const V n = vbslq_f32(is_w, nw, vbslq_f32(is_z, nz, vbslq_f32(is_y, ny, nx)));
  const V t = vbslq_f32(is_w, vdupq_laneq_f32(of, 3),
                        vbslq_f32(is_z, vdupq_laneq_f32(of, 2), vbslq_f32(is_y, vdupq_laneq_f32(of, 1), vdupq_laneq_f32(of, 0))));
  V e = vrsqrteq_f32(t);
  e = vmulq_f32(e, vrsqrtsq_f32(vmulq_f32(t, e), e));
  e = vmulq_f32(e, vrsqrtsq_f32(vmulq_f32(t, e), e));
  return vmulq_f32(n, vmulq_n_f32(e, 0.5f));
}

// a and then b
[[gnu::always_inline]] inline V Multiply(V a, V b) {
  const V at = vextq_f32(a, a, 3), bt = vextq_f32(b, b, 3);  // w x y z
  const V ab = vmulq_f32(a, b);
  const V sum = vfmaq_f32(ab, at, bt), rest = vfmsq_f32(ab, at, bt);
  const V w = vsubq_f32(rest, vextq_f32(sum, sum, 2));
  V v = vfmaq_laneq_f32(vmulq_laneq_f32(b, a, 3), a, b, 3);
  v = vfmaq_f32(v, Yzxw(a), Zxyw(b));
  v = vfmsq_f32(v, Zxyw(a), Yzxw(b));
  return vcopyq_laneq_f32(v, 3, w, 3);
}

// load: (ea) -> V; store: (ea, V); byte: (ea) -> uint8_t. Addresses as the game has them (of 16 bytes, rounded down in load and store).
struct Matrix { V r0, r1, r2, r3; };
// False: its rotation is kept as angles (the game's code does that).
template <class Load, class Byte> [[gnu::always_inline]] inline bool LocalMatrix(uint32_t object, Matrix &m, Load &&load, Byte &&byte) {
  if (byte(object + 242)) {
    m = {load(object), load(object + 16), load(object + 32), load(object + 48)};
    return true;
  }
  if (!(byte(object + 243) & 1))
    return false;
  const Rows r = RotationToMatrix(Multiply(load(object + 224), load(object + 160)));
  m = {r.r0, r.r1, r.r2, load(object + 128)};
  return true;
}

// object r4, where to r5 (its world: matrix, the matrix its points and normals are taken with turned over at + 64, scale + 128, rotation + 144), the parent's r6.
template <class Load, class Store, class Byte>
[[gnu::always_inline]] inline bool WorldMatrix(uint32_t object, uint32_t to, uint32_t parent, Load &&load, Store &&store, Byte &&byte) {
  Matrix m;
  if (!LocalMatrix(object, m, load, byte))
    return false;
  const V rotation = Multiply(load(parent + 144), MatrixToRotation(m.r0, m.r1, m.r2));
  const Rows r = RotationToMatrix(rotation);
  const V p0 = load(parent), p1 = load(parent + 16), p2 = load(parent + 32), p3 = load(parent + 48);
  const V scale = vmulq_f32(load(parent + 128), load(object + 192));
  const V place = vaddq_f32(vfmaq_laneq_f32(vmulq_laneq_f32(p0, m.r3, 0), p2, m.r3, 2), vfmaq_laneq_f32(vmulq_laneq_f32(p1, m.r3, 1), p3, m.r3, 3));
  const V b0 = vmulq_laneq_f32(r.r0, scale, 0), b1 = vmulq_laneq_f32(r.r1, scale, 1), b2 = vmulq_laneq_f32(r.r2, scale, 2);
  store(to + 128, scale);
  store(to + 144, rotation);
  store(to, b0);
  store(to + 16, b1);
  store(to + 32, b2);
  store(to + 48, place);
  const auto row = [&](uint32_t ea) {
    const V a = load(ea);
    return vfmaq_laneq_f32(vfmaq_laneq_f32(vfmaq_laneq_f32(vmulq_laneq_f32(b0, a, 0), b1, a, 1), b2, a, 2), place, a, 3);
  };
  const V c0 = row(object + 64), c1 = row(object + 80), c2 = row(object + 96), c3 = row(object + 112);
  const V h0 = vzip1q_f32(c0, c2), l0 = vzip2q_f32(c0, c2), h1 = vzip1q_f32(c1, c3), l1 = vzip2q_f32(c1, c3);
  store(to + 64, vzip1q_f32(h0, h1));
  store(to + 80, vzip2q_f32(h0, h1));
  store(to + 96, vzip1q_f32(l0, l1));
  store(to + 112, vzip2q_f32(l0, l1));
  return true;
}

}  // namespace fnxf_xiii::native_transforms
#endif  // __aarch64__
