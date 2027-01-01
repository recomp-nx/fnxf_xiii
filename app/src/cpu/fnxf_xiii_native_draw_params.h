// fnxf_xiii (2027-01-01, from FNXF XIII-2): a material's shader parameters as native code (the hooks: fnxf_xiii_native_draw_state.cpp).
//   VertexParameter sub_827B15E0, PixelParameter sub_823DC940: one float4 for a shader's parameter
//   MaterialConstants sub_8277FF48's lists: the material's float4s and matrices for its vertex and its pixel shader
// A group of registers is only marked when it became another (fnxf_xiii_native_device.h). The test: _claude/d3d_0101/test, main5.cpp.
#pragma once

#include <cstdint>
#include <cstring>

#include "fnxf_xiii_native_draw_state.h"

namespace fnxf_xiii::native_draw_params {

namespace nd = fnxf_xiii::native_device;

constexpr uint32_t kVertexParameters = 0x82C1'0044u, kVertexParametersClass = 0x8212'A8D0u;
constexpr uint32_t kPixelParameters = 0x82C1'0048u, kPixelParametersClass = 0x8212'A910u;
constexpr uint32_t kSceneValues = 0x82C0'BEA0u;  // -> +28: the scene's float4s

template <typename M> inline bool OwnClasses(M &m) {
  return m.Read(m.Read(kVertexParameters)) == kVertexParametersClass && m.Read(m.Read(kPixelParameters)) == kPixelParametersClass;
}
// 'count' registers from 'reg' on ('from': as they lie in the game's memory).
inline void Constants(nd::Record &r, bool pixel, uint32_t reg, const uint8_t *from, uint32_t count) {
  r.constant_marks[pixel] |= nd::WriteConstants(r.state, pixel, reg, from, count);
}
// The register a shader's parameter 'handle' (from 1) has: its table's entry before.
template <typename M> inline uint32_t Register(M &m, uint32_t shader, uint32_t handle) { return m.Read(m.Read(shader + 8) + handle * 8 - 4); }

template <typename M> inline void Parameter(nd::Record &r, M &m, bool pixel, uint32_t shader, uint32_t handle, const uint8_t *value) {
  if (handle) Constants(r, pixel, Register(m, shader, handle), value, 1);
}
// sub_823DBCB0: four registers in a row (handle 0 too: the entry before the table, as the engine reads it).
template <typename M> inline void VertexMatrix(nd::Record &r, M &m, uint32_t shader, uint32_t handle, uint32_t from) {
  Constants(r, false, Register(m, shader, handle), m.Bytes(from & ~15u), 4);
}

// sub_8277FF48 without its two calls (sub_8277F1A0, sub_8277FB68: the lights): r3 the material's template. 'lights' makes them, where the engine does.
template <typename M, typename F> inline void MaterialConstants(nd::Record &r, M &m, uint32_t t, F &&lights) {
  lights(0);
  const uint32_t vertex_shader = m.Read(t + 128), pixel_shader = m.Read(t + 132), scene = m.Read(m.Read(kSceneValues) + 28);
  // 8 bytes each: the handle, +4 the value's place in the scene's, +6 a matrix.
  uint32_t n = m.Read8(t + 68);
  for (uint32_t at = m.Read(t + 136); n; --n, at += 8) {
    const uint32_t handle = m.Read(at), from = scene + m.Read8(at + 4) * 16;
    if (m.Read8(at + 6))
      VertexMatrix(r, m, vertex_shader, handle, from);
    else
      Parameter(r, m, false, vertex_shader, handle, m.Bytes(from & ~15u));
  }
  constexpr uint8_t kZero[16] = {};
  Parameter(r, m, true, pixel_shader, m.Read(t + 96), kZero);
  Parameter(r, m, true, pixel_shader, m.Read(t + 100), kZero);
  lights(1);
  n = m.Read8(t + 69);
  for (uint32_t at = m.Read(t + 140); n; --n, at += 8)
    Parameter(r, m, true, pixel_shader, m.Read(at), m.Bytes((scene + m.Read8(at + 4) * 16) & ~15u));
  // 20 bytes each: four handles, +16 the matrix's place; its columns.
  n = m.Read8(t + 70);
  for (uint32_t at = m.Read(t + 144); n; --n, at += 20) {
    const uint32_t from = scene + m.Read8(at + 16) * 16;
    uint8_t row[4][16];
    for (uint32_t k = 0; k < 4; ++k) std::memcpy(row[k], m.Bytes((from + k * 16) & ~15u), 16);
    for (uint32_t k = 0; k < 4; ++k) {
      uint8_t column[16];
      for (uint32_t j = 0; j < 4; ++j) std::memcpy(column + j * 4, row[j] + k * 4, 4);
      Parameter(r, m, true, pixel_shader, m.Read(at + k * 4), column);
    }
  }
}

}  // namespace fnxf_xiii::native_draw_params
