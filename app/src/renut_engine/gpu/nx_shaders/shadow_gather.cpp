// fnxf_xiii (2026-12-28, from fnxf_xiii-2): see shadow_gather.h.
#include "renut_engine/gpu/nx_shaders/shadow_gather.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <vector>

namespace renut::nxs {

namespace {

struct Tap {
  std::string_view line;  // the whole line, without its end
  std::string_view dst;   // "r13.x"
  std::string_view tex, size, word, uv;
  char comp = 'x';        // the component read
  int kx = 0, ky = 0;     // the texel, from the one the weights are for
  bool ok = false;
};

bool IsName(std::string_view s) {
  if (s.empty())
    return false;
  for (char c : s)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.'))
      return false;
  return true;
}

// "-1.5" as a texel index (offset + 0.5), when it is one.
bool TexelOf(std::string_view s, int &k) {
  char buf[24];
  if (s.empty() || s.size() >= sizeof(buf))
    return false;
  std::memcpy(buf, s.data(), s.size());
  buf[s.size()] = 0;
  char *end = nullptr;
  const double v = std::strtod(buf, &end);
  if (end != buf + s.size())
    return false;
  const double t = v + 0.5;
  if (t != std::floor(t) || t < -8 || t > 8)
    return false;
  k = int(t);
  return true;
}

// "\tr13.x = tfetch2DLevel(dk_tex_b3, DK_TEX_SIZE_3, DK_TEX_WORD_3, r12.zy, float2(-0.5, -0.5), lod).x;"
Tap Parse(std::string_view line) {
  Tap t;
  t.line = line;
  static constexpr std::string_view kCall = " = tfetch2DLevel(";
  static constexpr std::string_view kTail = ", lod).";
  if (line.size() < 40 || line[0] != '\t')
    return t;
  const size_t eq = line.find(kCall);
  if (eq == std::string_view::npos)
    return t;
  t.dst = line.substr(1, eq - 1);
  const size_t dot = t.dst.find('.');
  if (!IsName(t.dst) || dot == std::string_view::npos || dot + 2 != t.dst.size())
    return t;
  size_t p = eq + kCall.size();
  auto field = [&](std::string_view &out) {
    const size_t c = line.find(", ", p);
    if (c == std::string_view::npos)
      return false;
    out = line.substr(p, c - p);
    p = c + 2;
    return IsName(out);
  };
  if (!field(t.tex) || !field(t.size) || !field(t.word) || !field(t.uv))
    return t;
  static constexpr std::string_view kOff = "float2(";
  if (line.substr(p, kOff.size()) != kOff)
    return t;
  p += kOff.size();
  const size_t comma = line.find(", ", p);
  const size_t close = line.find(')', p);
  if (comma == std::string_view::npos || close == std::string_view::npos || comma > close)
    return t;
  if (!TexelOf(line.substr(p, comma - p), t.kx) || !TexelOf(line.substr(comma + 2, close - comma - 2), t.ky))
    return t;
  p = close + 1;
  if (line.substr(p, kTail.size()) != kTail || line.size() != p + kTail.size() + 2 || line.back() != ';')
    return t;
  t.comp = line[p + kTail.size()];
  if (t.comp != 'x' && t.comp != 'y' && t.comp != 'z' && t.comp != 'w')
    return t;
  // A destination that is part of the coordinates: the taps after it read another place.
  if (t.dst.substr(0, dot) == t.uv.substr(0, t.uv.find('.')))
    return t;
  t.ok = true;
  return t;
}

bool SameSource(const Tap &a, const Tap &b) {
  return a.tex == b.tex && a.size == b.size && a.word == b.word && a.uv == b.uv && a.comp == b.comp;
}

// The run's lines, rewritten. False when no gather takes at least two of its taps.
bool Rewrite(const std::vector<Tap> &run, uint32_t serial, std::string &out) {
  const size_t n = run.size();
  for (size_t i = 0; i < n; i++)
    for (size_t j = i + 1; j < n; j++)
      if ((run[i].kx == run[j].kx && run[i].ky == run[j].ky) || run[i].dst == run[j].dst)
        return false;
  struct Gather {
    int x, y;
  };
  std::vector<Gather> gathers;
  std::vector<int> owner(n, -1);  // the gather a tap comes from
  for (;;) {
    int best = 1, bx = 0, by = 0;
    for (int y = -9; y <= 8; y++)
      for (int x = -9; x <= 8; x++) {
        int c = 0;
        for (size_t i = 0; i < n; i++)
          c += owner[i] < 0 && (run[i].kx == x || run[i].kx == x + 1) && (run[i].ky == y || run[i].ky == y + 1);
        if (c > best)
          best = c, bx = x, by = y;
      }
    if (best < 2)
      break;
    for (size_t i = 0; i < n; i++)
      if (owner[i] < 0 && (run[i].kx == bx || run[i].kx == bx + 1) && (run[i].ky == by || run[i].ky == by + 1))
        owner[i] = int(gathers.size());
    gathers.push_back({bx, by});
  }
  if (gathers.empty())
    return false;
  const Tap &f = run[0];
  const int comp = f.comp == 'x' ? 0 : f.comp == 'y' ? 1 : f.comp == 'z' ? 2 : 3;
  auto add = [&out](const char *fmt, ...) __attribute__((format(printf, 2, 3))) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    out += buf;
  };
  auto sv = [](std::string_view s) { return std::string(s); };
  const std::string tex = sv(f.tex), size = sv(f.size), word = sv(f.word), uv = sv(f.uv);
  size_t kept = 0;
  for (size_t i = 0; i < n; i++)
    kept += owner[i] < 0;
  add("\t// fnxf_xiii (ShadowGatherPass): %u taps of one texture as %u gathers and %u fetches\n", unsigned(n),
      unsigned(gathers.size()), unsigned(kept));
  add("\tif ((g_renutWordFx & 1u) == 0u || ((%s >> 20u) & 63u) == 0u)\n\t{\n", word.c_str());
  add("\t\tvec2 fxg%u_s = vec2(%s);\n", serial, size.c_str());
  add("\t\tvec2 fxg%u_b = floor(%s * fxg%u_s - 0.5);\n", serial, uv.c_str(), serial);
  for (size_t g = 0; g < gathers.size(); g++) {
    // Between the four texels: the gather's own rounding cannot pick others.
    add("\t\tvec4 fxg%u_%u = textureGather(%s, (fxg%u_b + vec2(%d.0, %d.0)) / fxg%u_s, %d);\n", serial, unsigned(g),
        tex.c_str(), serial, gathers[g].x + 1, gathers[g].y + 1, serial, comp);
  }
  for (size_t i = 0; i < n; i++) {
    if (owner[i] < 0) {
      out += '\t';
      out += run[i].line;
      out += '\n';
      continue;
    }
    const Gather &g = gathers[size_t(owner[i])];
    const bool right = run[i].kx == g.x + 1, down = run[i].ky == g.y + 1;
    // textureGather: x = (0, 1), y = (1, 1), z = (1, 0), w = (0, 0).
    const char c = down ? (right ? 'y' : 'x') : (right ? 'z' : 'w');
    add("\t\t%s = fxg%u_%d.%c;\n", sv(run[i].dst).c_str(), serial, owner[i], c);
  }
  out += "\t}\n\telse\n\t{\n";
  for (size_t i = 0; i < n; i++) {
    out += '\t';
    out += run[i].line;
    out += '\n';
  }
  out += "\t}\n";
  return true;
}

}  // namespace

std::string ShadowGatherPass(const std::string &glsl, bool pixel, uint32_t *runs_rewritten) {
  if (runs_rewritten)
    *runs_rewritten = 0;
  if (!pixel || glsl.find("tfetch2DLevel(dk_tex_b") == std::string::npos)
    return glsl;
  std::string out;
  out.reserve(glsl.size() + 2048);
  std::vector<Tap> run;
  uint32_t serial = 0;
  auto flush = [&] {
    if (run.empty())
      return;
    std::string text;
    // The shader weighs the texels itself (getWeights2D of the same texture and place): they are point fetches. Taps
    // without that can be a blur through a linear filter, which a gather is not.
    std::string weights = "getWeights2D(";
    weights += run[0].tex;
    weights += ", ";
    weights += run[0].size;
    weights += ", ";
    weights += run[0].uv;
    weights += ", ";
    if (run.size() >= 3 && glsl.find(weights) != std::string::npos && Rewrite(run, serial, text)) {
      out += text;
      serial++;
    } else {
      for (const Tap &t : run) {
        out += t.line;
        out += '\n';
      }
    }
    run.clear();
  };
  const std::string_view all(glsl);
  for (size_t p = 0; p < all.size();) {
    size_t e = all.find('\n', p);
    const bool has_end = e != std::string_view::npos;
    if (!has_end)
      e = all.size();
    const std::string_view line = all.substr(p, e - p);
    const Tap t = Parse(line);
    if (t.ok && has_end) {
      if (!run.empty() && !SameSource(run[0], t))
        flush();
      run.push_back(t);
    } else {
      flush();
      out += line;
      if (has_end)
        out += '\n';
    }
    p = has_end ? e + 1 : e;
  }
  flush();
  if (runs_rewritten)
    *runs_rewritten = serial;
  return serial ? out : glsl;
}

}  // namespace renut::nxs
