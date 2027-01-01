// fnxf_xiii (2027-01-01, from FNXF XIII-2): a material set for a draw, sub_82783560, as native code: its textures (sub_82782F90, sub_8277EED8,
// sub_8278BDA8) and its states. The engine has for each state a function that keeps the value in its own record (kState), one of the device
// object's that keeps it once more (kBlend), and under that Direct3D's setters. Here the three are one, and only called for a value that is another.
// The hooks: fnxf_xiii_native_draw_state.cpp. The test: _claude/d3d_0101/test, main5.cpp.
#pragma once

#include <bit>
#include <cstdint>

#include "fnxf_xiii_native_draw_state.h"

namespace fnxf_xiii::native_draw_material {

namespace nd = fnxf_xiii::native_device;
namespace nds = fnxf_xiii::native_draw_state;

constexpr uint32_t kDeviceObject = 0x82C1'0034u, kDeviceObjectClass = 0x8212'A508u;
constexpr uint32_t kTextureObject = 0x82C1'0054u, kTextureObjectClass = 0x8212'A7A8u;
constexpr uint32_t kState = 0x82C0'BDF0u;         // the engine's record of what is set; + 104: shaders forced on every draw (then the game's code)
constexpr uint32_t kSamplerTable = 0x82C0'BEA8u;  // 12 bytes a row
constexpr uint32_t kNoTexture = 0x82C0'D31Cu;     // -> the texture set for none
constexpr uint32_t kDrawFlags = 0x82C0'BFC8u;     // bit 6: no depth test for this effect
constexpr uint32_t kFlagsAnd = 0x82A9'8C10u, kFlagsOr = 0x82A9'8C14u;  // a debug menu's masks over a material's flags
constexpr uint32_t kDepthFunctionTable = 0x8212'D6F8u, kCullTable = 0x8212'D7ACu, kAlphaFunctionTable = 0x8200'10A8u;
constexpr uint32_t kSlopeScale = 0x8202'2130u, kReferenceScale = 0x8200'1330u;  // floats

template <typename M> inline bool OwnClasses(M &m) {
  return m.Read(m.Read(kDeviceObject)) == kDeviceObjectClass && m.Read(m.Read(kTextureObject)) == kTextureObjectClass;
}
template <typename M> inline float Float(M &m, uint32_t va) { return std::bit_cast<float>(m.Read(va)); }
inline uint32_t Bits(float v) { return std::bit_cast<uint32_t>(v); }

// sub_82781C18: a sampler's texture, when it is another.
template <typename M> inline void Texture(nd::Record &r, M &m, uint32_t sampler, uint32_t surface) {
  if (m.Read(kState + 16 + sampler * 4) == surface) return;
  m.Set(kState + 16 + sampler * 4, surface);
  m.Set(nds::kSamplers + sampler * 48, surface);
  nd::Set_826C6DA8(r, m, sampler, m.Read((surface ? surface : m.Read(kNoTexture)) + 112), (1ull << 63) >> (sampler + 32));
}
// sub_8278BDA8: one entry of the template's list ('m_': the material). The entry: +0 a texture, +8 it is its own (else one of the material's),
// +9 the row of the sampler table (-1: the defaults) and the material's texture, +10 the sampler. False: one of a vertex shader's, nothing done.
template <typename M> inline bool TextureBinding(nd::Record &r, M &m, uint32_t entry, uint32_t material) {
  const uint32_t sampler = m.Read8(entry + 10);
  if (sampler >= 16) return false;
  const int32_t row = int8_t(m.Read8(entry + 9));
  uint32_t texture = m.Read(entry);
  if (!m.Read8(entry + 8) && row != -1) {
    const uint32_t textures = int32_t(m.Read8(material + 84)) > row ? m.Read(material + 56) : 0;
    texture = textures ? m.Read(textures + uint32_t(row) * 4) : 0;
  }
  const uint32_t surface = texture ? m.Read(texture + 20) : 0;
  uint32_t mag = 2, min = 2, mip = 2, u = 0, v = 0;
  float bias = 0.0f;
  if (row != -1) {
    const uint32_t s = kSamplerTable + uint32_t(row) * 12;
    u = m.Read8(s + 4);
    v = m.Read8(s + 5);
    if (m.Read8(s + 7)) {
      bias = Float(m, s);
      mag = m.Read8(s + 8);
      min = m.Read8(s + 9);
      mip = m.Read8(s + 10);
    } else {
      mag = min = mip = 0;
    }
  }
  if (surface && m.Read(surface + 32) == 9) mag = min = mip = 1;  // a texture of kind 9 is not filtered
  Texture(r, m, sampler, surface);
  if (m.Read8(kState + 112 + sampler) != u || m.Read8(kState + 128 + sampler) != v) {
    m.Set8(kState + 112 + sampler, u), m.Set8(kState + 128 + sampler, v);
    nds::SamplerAddressKept(r, m, sampler, u, v, 0, 7);
  }
  // sub_827C2280: the filters and the bias in eighths (fctiwz's low byte)
  const float scaled = bias * 8.0f;
  const int32_t whole = scaled >= 2147483648.0f ? INT32_MAX : scaled > -2147483904.0f ? int32_t(scaled) : INT32_MIN;
  const uint32_t record = nds::kSamplers + sampler * 48, steps = uint32_t(whole) & 0xFF;
  m.Set(record + 36, mag), m.Set(record + 32, min), m.Set(record + 40, mip), m.Set8(record + 44, steps);
  nds::SamplerFilter(r, m, sampler, mag, min, mip, steps);
  return true;
}

template <typename M> struct Setter {
  nd::Record &r;
  M &m;
  void Own8(uint32_t at, uint32_t v) { m.Set8(kState + at, v & 0xFF); }
  void Own(uint32_t at, uint32_t v) { m.Set(kState + at, v); }
  void Kept8(uint32_t at, uint32_t v) { m.Set8(nds::kBlend + at, v & 0xFF); }
  void Kept(uint32_t at, uint32_t v) { m.Set(nds::kBlend + at, v); }
  bool Has(uint32_t at, uint32_t v) { return m.Read8(kState + at) == (v & 0xFF); }
  uint32_t Table(uint32_t table, uint32_t v) { return m.Read(table + v * 4); }

  void Blending(uint32_t v) {  // sub_82781B58
    if (Has(163, v)) return;
    Own8(163, v), Kept8(16, v);
    nd::Set_826C1B28(r, v);
  }
  // sub_82781C50: one of eight ways to blend.
  void BlendWay(uint32_t v) {
    Own8(160, v);
    if (v > 7 || v == 5) return;
    Blending(v != 0);
    if (!v) return;
    const uint32_t source = v >= 6 ? 5 : 6, destination = v == 7 ? 0 : v == 3 || v == 4 ? 1 : 7, operation = v == 2 || v == 4 || v == 6 ? 4 : 0;
    Kept(24, source), Kept(28, destination), Kept(36, source), Kept(40, destination), Kept(20, operation), Kept(32, operation);
    const uint32_t half = (Table(nds::kBlendTable, source) & 31) | (Table(nds::kBlendOpTable, operation) & 7) << 5 |
                          (Table(nds::kBlendTable, destination) & 31) << 8;
    nds::BlendWord(r, half | half << 16, 0x1FFF1FFFu);
  }
  void All(uint32_t at, uint32_t draw_flags) {
    const uint32_t flags = m.Read(at + 60), way = m.Read8(at + 82);
    if (const uint32_t v = draw_flags & 0x40 ? 0 : flags >> 6 & 1; !Has(165, v)) {  // the depth test
      Own8(165, v), Kept8(57, v);
      nd::Set_826C21B8(r, v);
    }
    if (const uint32_t v = m.Read8(at + 83); !Has(168, v)) {
      const uint32_t f = uint32_t(int32_t(int8_t(v)));
      Own8(168, v), Kept(52, f);
      nd::Set_826C2228(r, Table(kDepthFunctionTable, f));
    }
    if (const uint32_t v = flags >> 2 & 1; !Has(164, v)) {  // depth written
      Own8(164, v), Kept8(56, v);
      nd::Set_826C21F8(r, v);
    }
    Blending(way != 8);
    if (!Has(160, way)) BlendWay(way);
    if (const uint32_t v = m.Read8(at + 81); !Has(161, v)) {  // culling
      const uint32_t side = v == 1 ? 1 : v == 2 ? 2 : 0;
      Own8(161, v), Kept(136, side);
      nd::Set_826C1A90(r, Table(kCullTable, side));
    }
    if (const float bias = Float(m, at + 72), slope = Float(m, at + 68); !(Float(m, kState + 144) == bias && Float(m, kState + 148) == slope)) {
      Own(144, Bits(bias)), Own(148, Bits(slope)), Kept(60, Bits(bias)), Kept(64, Bits(slope));
      nd::Set_826C2598(r, Bits(bias));
      nd::Set_826C2660(r, Bits(slope * Float(m, kSlopeScale)));
    }
    if (const uint32_t v = flags >> 5 & 1; !Has(162, v)) {  // the alpha test
      Own8(162, v), Kept8(8, v);
      nd::Set_826C1AF0(r, v);
    }
    if (const float v = Float(m, at + 64); !Has(169, 4) || !(Float(m, kState + 108) == v)) {
      Own8(169, 4), Own(108, Bits(v)), Kept(0, 4), Kept(4, Bits(v));
      nd::Set_826C1FB0(r, Table(kAlphaFunctionTable, 4));
      const double x = double(v * Float(m, kReferenceScale));  // (fctidz's low word)
      nd::Set_826C1F50(r, uint32_t(x != x ? INT64_MIN : x >= 9223372036854775808.0 ? INT64_MAX : x < -9223372036854775808.0 ? INT64_MIN : int64_t(x)));
    }
    m.Set(at + 60, (flags & m.Read(kFlagsAnd)) | m.Read(kFlagsOr));
  }
};

// sub_82782F90: a template's textures, or none. 'other' takes the entries for a vertex shader.
template <typename M, typename F> inline void Textures(nd::Record &r, M &m, uint32_t material, F &&other) {
  if (!(m.Read(material + 60) >> 4 & 1)) {
    for (uint32_t i = 0; i < 16; ++i) Texture(r, m, i, 0);
    return;
  }
  const uint32_t t = m.Read(material + 48);
  if (!t) return;
  uint32_t entry = m.Read(t + 148);
  for (uint32_t n = m.Read8(t + 71); n; --n, entry += 12)
    if (!TextureBinding(r, m, entry, material)) other(entry);
}

}  // namespace fnxf_xiii::native_draw_material
