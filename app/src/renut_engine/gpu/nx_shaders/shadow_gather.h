// fnxf_xiii (2026-12-28, from fnxf_xiii-2): the game's shadow filter with fewer texture operations. More than half of the pixel
// shaders (10,637 of the store's 18,760) read the shadow map nine times, point filtered, at the 3x3 texels around the pixel's
// place in it, and weigh them themselves (getWeights2D):
//   r13.x = tfetch2DLevel(dk_tex_b3, DK_TEX_SIZE_3, DK_TEX_WORD_3, r12.zy, float2(-0.5, -0.5), lod).x;  ... nine lines
// A run of such lines (one texture, one coordinate, offsets of whole texels less a half) becomes textureGather calls,
// each giving four of the texels in one operation (two gathers and two of the fetches for the 3x3: four operations
// instead of nine). The texels are the same ones: the gather's coordinate is the corner between its four texels,
// worked out as getWeights2D works out the weights (floor(uv * size - 0.5)). The lines as they were stay for a
// texture drawn at a fraction of its size (dynamic resolution on, constant 914's bit 0, and the texture's descriptor
// word has a code), where the coordinates go through renutDrsUv. Translate applies it (xenos_glsl.cpp). Only runs whose shader also asks for the weights of the same texture and coordinate: taps
// without them can be a blur through a linear filter.
#pragma once

#include <cstdint>
#include <string>

namespace renut::nxs {

// The GLSL with its runs rewritten (the same text when it has none). runs_rewritten: how many.
std::string ShadowGatherPass(const std::string &glsl, bool pixel, uint32_t *runs_rewritten = nullptr);

}  // namespace renut::nxs
