// fnxf_xiii (2027-01-01, from FNXF XIII-2): the state calls the engine's drawing layer makes for every draw, as native code. The hooks:
// fnxf_xiii_native_draw_state.cpp.
//
// The layer sets a draw's state through functions that put the values into the engine's own tables and hand them to Direct3D's setters one at a time.
// Here each of them is one function, made of our setters (fnxf_xiii_native_device.h), and the engine's words are only written when they become another:
//   VertexStreams  sub_823DC388: all 16 vertex streams and the vertex declaration
//   SamplerFilter  sub_82466728, SamplerAddress sub_82466610 and sub_827D2CD0
//   BlendOps       sub_821F1510, BlendFactors sub_821F1488
// The test (_claude/d3d_0101/test, main4.cpp) compares them with the game's functions, all the way down.
//
// Guest addresses are written 0x823D'C388u: tools/direct_calls.py takes any 8-digit 82 number in app/src's code for a hooked function's name.
#pragma once

#include <bit>
#include <cstdint>

#include "fnxf_xiii_native_device.h"

namespace fnxf_xiii::native_draw_state {

namespace nd = fnxf_xiii::native_device;

constexpr uint32_t kDevice = 0x82C0'D318u;        // the pointer to the D3DDevice
constexpr uint32_t kStreams = 0x82C0'D368u;       // 16 bytes a stream: +4 the buffer, +8 the offset, +12 the stride
constexpr uint32_t kSamplers = 0x82C0'D680u;      // the engine's own record of the samplers, 48 bytes each
constexpr uint32_t kBlend = 0x82C0'D480u;         // and of the blend state
constexpr uint32_t kFilterTable = 0x8204'B524u;   // the engine's values as Direct3D's (read-only)
constexpr uint32_t kAddressTable = 0x8204'B510u;
constexpr uint32_t kBlendOpTable = 0x8200'1104u;
constexpr uint32_t kBlendTable = 0x8200'10C8u;
constexpr uint32_t kBiasStep = 0x8202'14C0u;      // a float: what one of the bias's steps is
constexpr uint32_t kAniso[8] = {0, 0, 2, 2, 3, 3, 3, 4};  // the game's table, read-only data

// 'M': the game's memory (Read, Read8, Write, Write8: a store only for another value).
template <typename M> inline void VertexStreams(nd::Record &r, M &m, uint32_t declaration) {
  for (uint32_t i = 0; i < 16; ++i) {
    const uint32_t s = kStreams + i * 16, buffer = m.Read(s + 4);
    nd::Set_826C3E50(r, m, i, buffer ? buffer + 32 : 0, m.Read(s + 8), m.Read(s + 12), (1ull << 63) >> ((95 - i) / 3 + 32));
  }
  nd::Set_826C7FF8(r, declaration ? m.Read(declaration + 4) : 0);
}
// r3 the sampler, r4 / r5 / r6 the engine's magnification, minification and mip filter, r7 the bias's steps (the low byte, signed).
template <typename M> inline void SamplerFilter(nd::Record &r, M &m, uint32_t sampler, uint32_t mag, uint32_t min, uint32_t mip, uint32_t bias) {
  const bool own = m.Read8(kSamplers + 28 + sampler * 48) == 1;
  const auto value = [&](uint32_t v) { return m.Read(kFilterTable + v * 4); };
  nd::Set_826C34D8(r, sampler, own ? value(mag) : 4, kAniso);
  nd::Set_826C3330(r, sampler, own ? value(min) : 4, kAniso);
  nd::Put(r.fetch[sampler * 6 + 3], own ? value(mip) : 1, 23, 2);
  nd::Set_826C3898(r, sampler, std::bit_cast<uint32_t>(float(int8_t(bias)) * std::bit_cast<float>(m.Read(kBiasStep))));
  nd::Put(r.fetch[sampler * 6 + 5], 2, 3, 2);
  nd::MarkSlot(r, sampler);
}
// r3 the sampler, r4 / r5 / r6 its address modes.
template <typename M> inline void SamplerAddress(nd::Record &r, M &m, uint32_t sampler, uint32_t u, uint32_t v, uint32_t w) {
  const auto value = [&](uint32_t mode) { return m.Read(kAddressTable + mode * 4) & 7; };
  nd::Word &f = r.fetch[sampler * 6];
  f = (f & ~0x7FC00u) | value(u) << 10 | value(v) << 13 | value(w) << 16;
  nd::MarkSlot(r, sampler);
}
// The engine's record of it first (r8 the border colour: kept, not handed on).
template <typename M> inline void SamplerAddressKept(nd::Record &r, M &m, uint32_t sampler, uint32_t u, uint32_t v, uint32_t w, uint32_t border) {
  const uint32_t record = kSamplers + sampler * 48;
  m.Set(record + 4, u), m.Set(record + 8, v), m.Set(record + 12, w), m.Set(record + 16, border);
  SamplerAddress(r, m, sampler, u, v, w);
}
// The blend factors' word; the four targets' follow from it.
inline void BlendWord(nd::Record &r, uint32_t value, uint32_t mask) {
  nd::Word &w = r.W(0x2EF8);
  w = (w & ~mask) | (value & mask);
  if (r.W(0x2EFC) >> 31) nd::BlendWrite(r);
}
// The operation, the colour's and the alpha's.
template <typename M> inline void BlendOps(nd::Record &r, M &m, uint32_t op) {
  m.Set(kBlend + 20, op), m.Set(kBlend + 32, op);
  const uint32_t v = m.Read(kBlendOpTable + op * 4) & 7;
  BlendWord(r, v << 5 | v << 21, 0x00E000E0u);
}
// The colour's source and destination factor, the alpha's.
template <typename M> inline void BlendFactors(nd::Record &r, M &m, uint32_t source, uint32_t destination, uint32_t source_alpha, uint32_t destination_alpha) {
  m.Set(kBlend + 24, source), m.Set(kBlend + 28, destination), m.Set(kBlend + 36, source_alpha), m.Set(kBlend + 40, destination_alpha);
  const auto value = [&](uint32_t v) { return m.Read(kBlendTable + v * 4) & 31; };
  BlendWord(r, value(source) | value(destination) << 8 | value(source_alpha) << 16 | value(destination_alpha) << 24, 0x1F1F1F1Fu);
}

}  // namespace fnxf_xiii::native_draw_state
