// fnxf_xiii (2027-01-01): sub_828B18D0 as native code: the tree of boxes the physics looks its bodies up in, built anew at every step (main thread, the most
// expensive function of the game's own there). A node has the box of all its bodies; they are parted at the middle of the longest side of the box of their
// centres, and the halves are built the same way. The game's code loads a vector and goes through the condition register for each comparison of two numbers.
// The same nodes, byte for byte, its two odd cases with them (a half without a body gets one leaf and no link to it).
//
// Tree (r3): + 4 the nodes' vector (begin, end, room), + 16 -> the bodies' numbers, + 20 -> their centres (16 bytes each), + 32 nodes used,
// + 40 the bodies (160 bytes each), + 44 what moves them (112 bytes each, the box at + 64). Node (64 bytes): box, + 32 left, + 34 right, + 36 body,
// + 38 parent, + 42 the number of the next node that is not below it, + 44 .. + 60 what a leaf keeps of its body.
// Test: tests/fnxf_xiii/_claude/transforms_0101 (tb.cpp).
#pragma once

#if defined(__aarch64__)

#include <arm_neon.h>

#include <cstdint>
#include <cstring>

namespace fnxf_xiii::native_tree {

inline uint32_t U32(const uint8_t *p) { uint32_t v; std::memcpy(&v, p, 4); return __builtin_bswap32(v); }
inline uint16_t U16(const uint8_t *p) { uint16_t v; std::memcpy(&v, p, 2); return __builtin_bswap16(v); }
inline float F32(const uint8_t *p) { const uint32_t v = U32(p); float f; std::memcpy(&f, &v, 4); return f; }
inline void Put32(uint8_t *p, uint32_t v) { v = __builtin_bswap32(v); std::memcpy(p, &v, 4); }
inline void Put16(uint8_t *p, uint32_t v) { const uint16_t h = __builtin_bswap16(uint16_t(v)); std::memcpy(p, &h, 2); }
inline float32x4_t Vec(const uint8_t *p) { return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }
inline void PutVec(uint8_t *p, float32x4_t v) { vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v))); }

// grow(): the nodes' vector is full: one more (the game's code). mark(ea, bytes): written.
template <class Grow, class Mark> struct Builder {
  uint8_t *const base;
  const uint32_t tree;
  Grow &grow;
  Mark &mark;

  uint32_t Take() {  // a node's number
    const uint32_t begin = U32(base + tree + 4);
    if (!begin || int32_t(U32(base + tree + 32)) >= (int32_t(U32(base + tree + 8) - begin) >> 6))
      grow();
    return U32(base + tree + 32);
  }
  uint32_t Node(uint32_t n) const { return U32(base + tree + 4) + n * 64; }
  void Count(uint32_t n) {
    Put32(base + tree + 32, n);
    mark(tree + 32, 4);
  }
  void Leaf(uint32_t node, uint32_t body, uint32_t parent) {
    uint8_t *const to = base + node;
    const uint8_t *const b = base + (body * 160 + U32(base + tree + 40)), *const m = base + (body * 112 + U32(base + tree + 44));
    vst1q_u8(to, vld1q_u8(m + 64));
    vst1q_u8(to + 16, vld1q_u8(m + 80));
    Put32(to + 32, 0xFFFFFFFFu);
    Put16(to + 36, body);
    Put16(to + 38, parent);
    Put16(to + 44, 0xFFFFu);
    std::memcpy(to + 46, b + 68, 2);
    std::memcpy(to + 48, m + 102, 2);
    Put16(to + 50, b[75]);
    Put16(to + 52, b[74]);
    to[56] = b[84];
    std::memcpy(to + 60, b + 76, 4);
    mark(node, 64);
  }
  // The bodies first .. first + count - 1. keep: a node whose box is what it was at the last step is left as it is, with all below it.
  uint32_t Build(uint32_t parent, uint32_t first, int32_t count, bool keep) {
    const uint32_t n = Take(), node = Node(n);
    const uint32_t numbers = U32(base + U32(base + tree + 16)) + first * 4;
    uint8_t *const at = base + numbers;
    const uint8_t *const centres = base + U32(base + U32(base + tree + 20)), *const boxes = base + U32(base + tree + 44) + 64;
    Count(n + 1);
    if (count <= 1) {
      Leaf(node, U32(at), parent);
      return n;
    }
    float32x4_t least, most, low, high;
    {
      const uint32_t body = U32(at);
      least = most = Vec(centres + body * 16);
      low = Vec(boxes + body * 112), high = Vec(boxes + body * 112 + 16);
    }
    for (int32_t i = 1; i < count; ++i) {
      const uint32_t body = U32(at + i * 4);
      const float32x4_t c = Vec(centres + body * 16);
      least = vminq_f32(least, c), most = vmaxq_f32(most, c);
      low = vminq_f32(low, Vec(boxes + body * 112)), high = vmaxq_f32(high, Vec(boxes + body * 112 + 16));
    }
    if (keep) {
      const float32x4_t off = vaddq_f32(vabdq_f32(Vec(base + node), low), vabdq_f32(Vec(base + node + 16), high));
      const float32x4_t three = vcopyq_laneq_f32(off, 3, off, 0);
      if (vmaxvq_f32(three) <= 1.0e-6f) {
        const int32_t next = int16_t(U16(base + node + 42));
        if (next >= int32_t(n + 1))
          Count(uint32_t(next));
        return n;
      }
    }
    PutVec(base + node, low);
    PutVec(base + node + 16, high);
    const float32x4_t side = vsubq_f32(most, least), middle = vmulq_n_f32(vaddq_f32(least, most), 0.5f);
    const float x = side[0], y = side[1], z = side[2];
    const int axis = x > z || y > z ? (x > y ? 0 : 1) : 2;
    const float pivot = middle[axis];
    const uint8_t *const along = centres + axis * 4;
    const auto value = [&](int32_t i) { return F32(along + U32(at + i * 4) * 16); };
    int32_t from = 0, to = count - 1;
    while (from < to) {
      // (both ends at once, as the game does: a body at the end that belongs there is passed with each one passed at the beginning)
      while (from < to && pivot >= value(from)) {
        ++from;
        const bool there = value(to) >= pivot;
        to -= there && from < to;
      }
      while (from < to && value(to) > pivot)
        --to;
      if (from < to) {
        uint32_t a, b;
        std::memcpy(&a, at + from * 4, 4);
        std::memcpy(&b, at + to * 4, 4);
        std::memcpy(at + from * 4, &b, 4);
        std::memcpy(at + to * 4, &a, 4);
        ++from, --to;
      }
    }
    mark(numbers, uint32_t(count) * 4);
    if (from == 0) {
      const uint32_t leaf = Take();
      Count(leaf + 1);
      Leaf(Node(leaf), U32(at), n);
    } else {
      Put16(base + node + 32, Build(n, first, from, keep));
    }
    if (count == from) {
      const uint32_t leaf = Take();
      Count(leaf + 1);
      Leaf(Node(leaf), U32(at + from * 4), n);
    } else {
      Put16(base + node + 34, Build(n, first + uint32_t(from), count - from, keep));
    }
    Put16(base + node + 36, 0xFFFFu);
    Put16(base + node + 38, parent);
    mark(node, 64);
    return n;
  }
};

}  // namespace fnxf_xiii::native_tree
#endif  // __aarch64__
