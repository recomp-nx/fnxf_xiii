// fnxf_xiii (2027-01-01): the reverb of the game's audio mixer (sub_829CA770: a second input with the send of the first, one output) as a native loop.
// Made from the game's code by _claude/sound_0101/reverb (tr.py, emit.py): a sample is one straight run of 700 PowerPC instructions; 24 delay lines,
// 10 delays of one or two samples and some 190 fixed cells of the state, every one read from memory and written back at each sample. Here the
// cells are locals for the whole call (the written ones stored at its end) and only the delay lines stay in memory. In single precision: the lines are
// floats, so nothing is converted, and every operation rounds as the 360's does: the same bits as there.
//
// 'Fits' looks at the positions in the state first: one out of its line, and the game's own code has to run.
#pragma once

#include <cstdint>
#include <cstring>

namespace fnxf_xiii::native_reverb {

inline uint32_t LoadU(const uint8_t *p, uint32_t at) {
  uint32_t u;
  std::memcpy(&u, p + at, 4);
  return __builtin_bswap32(u);
}
inline float LoadF(const uint8_t *p, uint32_t at) {
  const uint32_t u = LoadU(p, at);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
inline void StoreU(uint8_t *p, uint32_t at, uint32_t u) {
  u = __builtin_bswap32(u);
  std::memcpy(p + at, &u, 4);
}
inline void StoreF(uint8_t *p, uint32_t at, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  StoreU(p, at, u);
}
inline float Fma(float a, float b, float c) { return __builtin_fmaf(a, b, c); }

constexpr uint32_t kStateBytes = 219568;  // what the loop touches
struct Position { uint32_t cell, most; };
inline constexpr Position kPositions[] = {
    {67660, 0x1FF},
    {68212, 0x7F},
    {68216, 0x7F},
    {76428, 0x7FF},
    {77492, 0xFF},
    {77496, 0xFF},
    {79564, 0x1FF},
    {79568, 0x1FF},
    {83684, 0x3FF},
    {85760, 0x1FF},
    {85764, 0x1FF},
    {87832, 0x1FF},
    {87836, 0x1FF},
    {104312, 0xFFF},
    {106408, 0x1FF},
    {106412, 0x1FF},
    {108480, 0x1FF},
    {108484, 0x1FF},
    {124960, 0xFFF},
    {133200, 0x7FF},
    {133204, 0x7FF},
    {141416, 0x7FF},
    {141420, 0x7FF},
    {149636, 0x7FF},
    {149640, 0x7FF},
    {153756, 0x3FF},
    {153760, 0x3FF},
    {170164, 0xFFF},
    {178408, 0x7FF},
    {178412, 0x7FF},
    {186624, 0x7FF},
    {186628, 0x7FF},
    {194844, 0x7FF},
    {194848, 0x7FF},
    {198964, 0x3FF},
    {198968, 0x3FF},
    {215372, 0xFFF},
    {217472, 0x1FF},
    {217476, 0x1FF},
    {219544, 0x1FF},
    {219548, 0x1FF},
    {87864, 1},
    {87884, 1},
    {87912, 1},
    {104348, 1},
    {108512, 1},
    {108532, 1},
    {108560, 1},
    {124996, 1},
    {170200, 1},
    {215408, 1},
};
struct Line { uint32_t at, cell, mask; };  // a delay line that is written: its place, its position's cell
inline constexpr Line kLines[] = {
    {65612, 67660, 0x1FF},
    {67700, 68212, 0x7F},
    {68236, 76428, 0x7FF},
    {76468, 77492, 0xFF},
    {77516, 79564, 0x1FF},
    {79588, 83684, 0x3FF},
    {85784, 87832, 0x1FF},
    {87928, 104312, 0xFFF},
    {106432, 108480, 0x1FF},
    {108576, 124960, 0xFFF},
    {133224, 141416, 0x7FF},
    {141444, 149636, 0x7FF},
    {149660, 153756, 0x3FF},
    {153780, 170164, 0xFFF},
    {178432, 186624, 0x7FF},
    {186652, 194844, 0x7FF},
    {194868, 198964, 0x3FF},
    {198988, 215372, 0xFFF},
    {83712, 85760, 0x1FF},
    {104360, 106408, 0x1FF},
    {125008, 133200, 0x7FF},
    {170216, 178408, 0x7FF},
    {215424, 217472, 0x1FF},
    {217496, 219544, 0x1FF},
};

inline bool Fits(const uint8_t *state) {
  for (const Position &p : kPositions)
    if (LoadU(state, p.cell) > p.most)
      return false;
  return true;
}

// state: the reverb's; in1, in2, out: guest addresses of n samples. mark(ea, bytes): a range of guest memory was written (state_ea: the state's).
template <class Mark>
void Run(uint8_t *base, uint32_t state_ea, uint32_t in2, uint32_t out, uint32_t in1, uint32_t n, float step, Mark &&mark) {
  uint8_t *const state = base + state_ea;
  constexpr float kOne = 1.0f, kTwo = 2.0f, kEight = 8.0f;
  const float target = LoadF(state, 0);
  float gain = step > 0.0f ? 0.0f : target;  // the wet part, from 0 up to the target where 'step' says how fast
  uint32_t first[sizeof(kLines) / sizeof(kLines[0])];
  for (uint32_t k = 0; const Line &l : kLines)
    first[k++] = LoadU(state, l.cell);
  const float c_4 = LoadF(state, 4);
  const float c_65604 = LoadF(state, 65604);
  const float c_65608 = LoadF(state, 65608);
  const uint32_t i_67664 = LoadU(state, 67664);
  const uint32_t i_67668 = LoadU(state, 67668);
  const uint32_t i_67672 = LoadU(state, 67672);
  const float c_67676 = LoadF(state, 67676);
  const float c_67680 = LoadF(state, 67680);
  const float c_67684 = LoadF(state, 67684);
  const float c_68224 = LoadF(state, 68224);
  const float c_68228 = LoadF(state, 68228);
  const uint32_t i_76432 = LoadU(state, 76432);
  const uint32_t i_76436 = LoadU(state, 76436);
  const uint32_t i_76440 = LoadU(state, 76440);
  const float c_76444 = LoadF(state, 76444);
  const float c_76448 = LoadF(state, 76448);
  const float c_76452 = LoadF(state, 76452);
  const float c_77504 = LoadF(state, 77504);
  const float c_77508 = LoadF(state, 77508);
  const float c_79576 = LoadF(state, 79576);
  const float c_79580 = LoadF(state, 79580);
  const uint32_t i_83688 = LoadU(state, 83688);
  const uint32_t i_83692 = LoadU(state, 83692);
  const float c_83696 = LoadF(state, 83696);
  const float c_83700 = LoadF(state, 83700);
  const float c_85772 = LoadF(state, 85772);
  const float c_85776 = LoadF(state, 85776);
  const float c_87844 = LoadF(state, 87844);
  const float c_87848 = LoadF(state, 87848);
  const float c_87868 = LoadF(state, 87868);
  const float c_87888 = LoadF(state, 87888);
  const float c_87892 = LoadF(state, 87892);
  const float c_87896 = LoadF(state, 87896);
  const float c_87916 = LoadF(state, 87916);
  const float c_87920 = LoadF(state, 87920);
  const uint32_t i_104316 = LoadU(state, 104316);
  const uint32_t i_104320 = LoadU(state, 104320);
  const float c_104324 = LoadF(state, 104324);
  const float c_104328 = LoadF(state, 104328);
  const float c_104352 = LoadF(state, 104352);
  const float c_106420 = LoadF(state, 106420);
  const float c_106424 = LoadF(state, 106424);
  const float c_108492 = LoadF(state, 108492);
  const float c_108496 = LoadF(state, 108496);
  const float c_108516 = LoadF(state, 108516);
  const float c_108536 = LoadF(state, 108536);
  const float c_108540 = LoadF(state, 108540);
  const float c_108544 = LoadF(state, 108544);
  const float c_108564 = LoadF(state, 108564);
  const float c_108568 = LoadF(state, 108568);
  const uint32_t i_124964 = LoadU(state, 124964);
  const float c_124972 = LoadF(state, 124972);
  const float c_125000 = LoadF(state, 125000);
  const float c_133212 = LoadF(state, 133212);
  const float c_133216 = LoadF(state, 133216);
  const float c_141428 = LoadF(state, 141428);
  const float c_141432 = LoadF(state, 141432);
  const float c_141436 = LoadF(state, 141436);
  const float c_149648 = LoadF(state, 149648);
  const float c_149652 = LoadF(state, 149652);
  const float c_153768 = LoadF(state, 153768);
  const float c_153772 = LoadF(state, 153772);
  const uint32_t i_170168 = LoadU(state, 170168);
  const float c_170176 = LoadF(state, 170176);
  const float c_170204 = LoadF(state, 170204);
  const float c_170208 = LoadF(state, 170208);
  const float c_178420 = LoadF(state, 178420);
  const float c_178424 = LoadF(state, 178424);
  const float c_186636 = LoadF(state, 186636);
  const float c_186640 = LoadF(state, 186640);
  const float c_186644 = LoadF(state, 186644);
  const float c_194856 = LoadF(state, 194856);
  const float c_194860 = LoadF(state, 194860);
  const float c_198976 = LoadF(state, 198976);
  const float c_198980 = LoadF(state, 198980);
  const uint32_t i_215376 = LoadU(state, 215376);
  const uint32_t i_215380 = LoadU(state, 215380);
  const float c_215384 = LoadF(state, 215384);
  const float c_215388 = LoadF(state, 215388);
  const float c_215412 = LoadF(state, 215412);
  const float c_215416 = LoadF(state, 215416);
  const float c_217484 = LoadF(state, 217484);
  const float c_217488 = LoadF(state, 217488);
  const float c_219556 = LoadF(state, 219556);
  const float c_219560 = LoadF(state, 219560);
  const bool t_87864 = LoadU(state, 87864) != 0;
  const bool t_87884 = LoadU(state, 87884) != 0;
  const bool t_87912 = LoadU(state, 87912) != 0;
  const bool t_104348 = LoadU(state, 104348) != 0;
  const bool t_108512 = LoadU(state, 108512) != 0;
  const bool t_108532 = LoadU(state, 108532) != 0;
  const bool t_108560 = LoadU(state, 108560) != 0;
  const bool t_124996 = LoadU(state, 124996) != 0;
  const bool t_170200 = LoadU(state, 170200) != 0;
  const bool t_215408 = LoadU(state, 215408) != 0;
  uint32_t i_67660 = LoadU(state, 67660);
  float c_67688 = LoadF(state, 67688);
  float c_67692 = LoadF(state, 67692);
  float c_67696 = LoadF(state, 67696);
  uint32_t i_68212 = LoadU(state, 68212);
  uint32_t i_68216 = LoadU(state, 68216);
  float c_68232 = LoadF(state, 68232);
  uint32_t i_76428 = LoadU(state, 76428);
  float c_76456 = LoadF(state, 76456);
  float c_76460 = LoadF(state, 76460);
  float c_76464 = LoadF(state, 76464);
  uint32_t i_77492 = LoadU(state, 77492);
  uint32_t i_77496 = LoadU(state, 77496);
  float c_77512 = LoadF(state, 77512);
  uint32_t i_79564 = LoadU(state, 79564);
  uint32_t i_79568 = LoadU(state, 79568);
  float c_79584 = LoadF(state, 79584);
  uint32_t i_83684 = LoadU(state, 83684);
  float c_83704 = LoadF(state, 83704);
  float c_83708 = LoadF(state, 83708);
  uint32_t i_85760 = LoadU(state, 85760);
  uint32_t i_85764 = LoadU(state, 85764);
  float c_85780 = LoadF(state, 85780);
  uint32_t i_87832 = LoadU(state, 87832);
  uint32_t i_87836 = LoadU(state, 87836);
  float c_87852 = LoadF(state, 87852);
  float c_87856 = LoadF(state, 87856);
  float c_87860 = LoadF(state, 87860);
  float c_87872 = LoadF(state, 87872);
  float c_87876 = LoadF(state, 87876);
  float c_87880 = LoadF(state, 87880);
  float c_87900 = LoadF(state, 87900);
  float c_87904 = LoadF(state, 87904);
  float c_87908 = LoadF(state, 87908);
  float c_87924 = LoadF(state, 87924);
  uint32_t i_104312 = LoadU(state, 104312);
  float c_104332 = LoadF(state, 104332);
  float c_104336 = LoadF(state, 104336);
  float c_104340 = LoadF(state, 104340);
  float c_104344 = LoadF(state, 104344);
  float c_104356 = LoadF(state, 104356);
  uint32_t i_106408 = LoadU(state, 106408);
  uint32_t i_106412 = LoadU(state, 106412);
  float c_106428 = LoadF(state, 106428);
  uint32_t i_108480 = LoadU(state, 108480);
  uint32_t i_108484 = LoadU(state, 108484);
  float c_108500 = LoadF(state, 108500);
  float c_108504 = LoadF(state, 108504);
  float c_108508 = LoadF(state, 108508);
  float c_108520 = LoadF(state, 108520);
  float c_108524 = LoadF(state, 108524);
  float c_108528 = LoadF(state, 108528);
  float c_108548 = LoadF(state, 108548);
  float c_108552 = LoadF(state, 108552);
  float c_108556 = LoadF(state, 108556);
  float c_108572 = LoadF(state, 108572);
  uint32_t i_124960 = LoadU(state, 124960);
  float c_124980 = LoadF(state, 124980);
  float c_124988 = LoadF(state, 124988);
  float c_124992 = LoadF(state, 124992);
  float c_125004 = LoadF(state, 125004);
  uint32_t i_133200 = LoadU(state, 133200);
  uint32_t i_133204 = LoadU(state, 133204);
  float c_133220 = LoadF(state, 133220);
  uint32_t i_141416 = LoadU(state, 141416);
  uint32_t i_141420 = LoadU(state, 141420);
  float c_141440 = LoadF(state, 141440);
  uint32_t i_149636 = LoadU(state, 149636);
  uint32_t i_149640 = LoadU(state, 149640);
  float c_149656 = LoadF(state, 149656);
  uint32_t i_153756 = LoadU(state, 153756);
  uint32_t i_153760 = LoadU(state, 153760);
  float c_153776 = LoadF(state, 153776);
  uint32_t i_170164 = LoadU(state, 170164);
  float c_170184 = LoadF(state, 170184);
  float c_170192 = LoadF(state, 170192);
  float c_170196 = LoadF(state, 170196);
  float c_170212 = LoadF(state, 170212);
  uint32_t i_178408 = LoadU(state, 178408);
  uint32_t i_178412 = LoadU(state, 178412);
  float c_178428 = LoadF(state, 178428);
  uint32_t i_186624 = LoadU(state, 186624);
  uint32_t i_186628 = LoadU(state, 186628);
  float c_186648 = LoadF(state, 186648);
  uint32_t i_194844 = LoadU(state, 194844);
  uint32_t i_194848 = LoadU(state, 194848);
  float c_194864 = LoadF(state, 194864);
  uint32_t i_198964 = LoadU(state, 198964);
  uint32_t i_198968 = LoadU(state, 198968);
  float c_198984 = LoadF(state, 198984);
  uint32_t i_215372 = LoadU(state, 215372);
  float c_215392 = LoadF(state, 215392);
  float c_215396 = LoadF(state, 215396);
  float c_215400 = LoadF(state, 215400);
  float c_215404 = LoadF(state, 215404);
  float c_215420 = LoadF(state, 215420);
  uint32_t i_217472 = LoadU(state, 217472);
  uint32_t i_217476 = LoadU(state, 217476);
  float c_217492 = LoadF(state, 217492);
  uint32_t i_219544 = LoadU(state, 219544);
  uint32_t i_219548 = LoadU(state, 219548);
  float c_219564 = LoadF(state, 219564);
  for (uint32_t at = 0, end = n * 4; at != end; at += 4) {
    const uint32_t v1 = (i_67660 << 2);
    const uint32_t v2 = i_67660 - i_67664;
    const uint32_t v3 = i_67660 - i_67668;
    const uint32_t v4 = i_67660 - i_67672;
    const uint32_t v5 = (v2 << 2) & 0x7FCu;
    const uint32_t v6 = (v3 << 2) & 0x7FCu;
    const uint32_t v7 = (v4 << 2) & 0x7FCu;
    const float v8 = LoadF(state, 65612 + v5);
    const float v9 = c_67692 + c_67688;
    const float v10 = LoadF(state, 65612 + v6);
    const float v11 = c_67676 * v8;
    const float v12 = LoadF(state, 65612 + v7);
    const float v13 = c_67680 * v10;
    const float v14 = c_67684 * v12;
    const float v15 = LoadF(base, in1 + at);
    StoreF(state, 65612 + v1, v15);
    const uint32_t v16 = i_67660 + 1;
    const uint32_t v17 = v16 & 0x1FFu;
    const uint32_t v18 = (i_68216 << 2);
    const uint32_t v19 = (i_68212 << 2);
    const float v20 = LoadF(state, 67700 + v18);
    const float v21 = Fma(c_68224, v20, v9);
    StoreF(state, 67700 + v19, v21);
    const uint32_t v22 = i_68216 + 1;
    const uint32_t v23 = i_68212 + 1;
    const float v24 = Fma(c_68228, v21, v20);
    const uint32_t v25 = v22 & 0x7Fu;
    const uint32_t v26 = v23 & 0x7Fu;
    const uint32_t v27 = i_76428 - i_76432;
    const uint32_t v28 = (v27 << 2) & 0x1FFCu;
    const float v29 = c_76460 + c_76456;
    const uint32_t v30 = i_76428 - i_76436;
    const uint32_t v31 = i_76428 - i_76440;
    const uint32_t v32 = (v30 << 2) & 0x1FFCu;
    const float v33 = LoadF(state, 68236 + v28);
    const uint32_t v34 = (v31 << 2) & 0x1FFCu;
    const float v35 = v33 * c_76444;
    const float v36 = LoadF(state, 68236 + v32);
    const uint32_t v37 = (i_76428 << 2);
    const float v38 = c_76448 * v36;
    const float v39 = LoadF(state, 68236 + v34);
    const float v40 = c_76452 * v39;
    StoreF(state, 68236 + v37, c_68232);
    const uint32_t v41 = i_76428 + 1;
    const uint32_t v42 = v41 & 0x7FFu;
    const uint32_t v43 = (i_77496 << 2);
    const uint32_t v44 = (i_77492 << 2);
    const float v45 = LoadF(state, 76468 + v43);
    const float v46 = Fma(v45, c_77504, v29);
    StoreF(state, 76468 + v44, v46);
    const uint32_t v47 = i_77496 + 1;
    const float v48 = Fma(c_77508, v46, v45);
    const uint32_t v49 = i_77492 + 1;
    const uint32_t v50 = v47 & 0xFFu;
    const uint32_t v51 = v49 & 0xFFu;
    const uint32_t v52 = (i_79568 << 2);
    const uint32_t v53 = (i_79564 << 2);
    const float v54 = LoadF(state, 77516 + v52);
    const float v55 = Fma(c_79576, v54, c_77512);
    StoreF(state, 77516 + v53, v55);
    const float v56 = Fma(v55, c_79580, v54);
    const uint32_t v57 = i_79568 + 1;
    const uint32_t v58 = i_79564 + 1;
    const uint32_t v59 = v57 & 0x1FFu;
    const uint32_t v60 = v58 & 0x1FFu;
    const float v61 = c_65608 * c_77512;
    const uint32_t v62 = i_83684 - i_83688;
    const float v63 = c_65604 * c_68232;
    const uint32_t v64 = i_83684 - i_83692;
    const uint32_t v65 = (v62 << 2) & 0xFFCu;
    const uint32_t v66 = (i_83684 << 2);
    const float v67 = LoadF(state, 79588 + v65);
    const uint32_t v68 = (v64 << 2) & 0xFFCu;
    const float v69 = v67 * c_83696;
    const float v70 = v61 + v63;
    const float v71 = LoadF(state, 79588 + v68);
    const float v72 = v71 * c_83700;
    StoreF(state, 79588 + v66, c_79584);
    const uint32_t v73 = i_83684 + 1;
    const uint32_t v74 = v73 & 0x3FFu;
    const float v75 = v70 + c_67696;
    const uint32_t v76 = (i_87836 << 2);
    const float v77 = LoadF(state, 85784 + v76);
    const float v78 = Fma(v77, c_87844, c_85780);
    const uint32_t v79 = (i_87832 << 2);
    const float v80 = v75 * c_4;
    const float v81 = Fma(c_87848, v78, v77);
    const float v82 = c_87852 + c_76464;
    StoreF(state, 85784 + v79, v78);
    const uint32_t v83 = i_87836 + 1;
    const uint32_t v84 = v83 & 0x1FFu;
    const uint32_t v85 = i_87832 + 1;
    const uint32_t v86 = v85 & 0x1FFu;
    const float v88 = t_87864 ? c_87860 : c_87856;
    const float v89 = Fma(v88, c_87868, v82);
    const float v91 = t_87884 ? c_87880 : c_87876;
    const float v92 = v91 * c_87896;
    const float v93 = Fma(v91, c_87892, c_87872);
    const float v94 = Fma(c_87888, v93, v92);
    const float v96 = t_87912 ? c_87908 : c_87904;
    const float v97 = c_87924 * kEight;
    const float v98 = Fma(v96, c_87920, c_87900);
    const float v99 = c_87916 * v98;
    const float v101 = t_104348 ? c_104344 : c_104340;
    const float v102 = c_104352 * v101;
    const uint32_t v103 = (i_104312 << 2);
    const uint32_t v104 = i_104312 - i_104316;
    const uint32_t v105 = i_104312 - i_104320;
    const uint32_t v106 = (v104 << 2) & 0x3FFCu;
    const uint32_t v107 = (v105 << 2) & 0x3FFCu;
    const float v108 = LoadF(state, 87928 + v106);
    const float v109 = LoadF(state, 87928 + v107);
    const float v110 = v108 * c_104324;
    const float v111 = v109 * c_104328;
    StoreF(state, 87928 + v103, v97);
    const uint32_t v112 = i_104312 + 1;
    const uint32_t v113 = v112 & 0xFFFu;
    const float v114 = c_108500 + c_76464;
    const uint32_t v115 = (i_108484 << 2);
    const uint32_t v116 = (i_108480 << 2);
    const float v117 = LoadF(state, 106432 + v115);
    const float v118 = Fma(v117, c_108492, c_106428);
    StoreF(state, 106432 + v116, v118);
    const uint32_t v119 = i_108480 + 1;
    const float v120 = Fma(c_108496, v118, v117);
    const uint32_t v121 = v119 & 0x1FFu;
    const uint32_t v122 = i_108484 + 1;
    const uint32_t v123 = v122 & 0x1FFu;
    const float v125 = t_108512 ? c_108508 : c_108504;
    const float v126 = Fma(v125, c_108516, v114);
    const float v128 = t_108532 ? c_108528 : c_108524;
    const float v129 = Fma(c_108540, v128, c_108520);
    const float v130 = v128 * c_108544;
    const float v131 = Fma(v129, c_108536, v130);
    const float v133 = t_108560 ? c_108556 : c_108552;
    const float v134 = Fma(v133, c_108568, c_108548);
    const float v135 = c_108572 * kEight;
    const float v136 = c_108564 * v134;
    const uint32_t v137 = i_124960 - i_124964;
    const uint32_t v138 = (v137 << 2) & 0x3FFCu;
    const uint32_t v139 = (i_124960 << 2);
    const float v140 = LoadF(state, 108576 + v138);
    const float v141 = v140 * c_124972;
    StoreF(state, 108576 + v139, v135);
    const uint32_t v142 = i_124960 + 1;
    const uint32_t v143 = v142 & 0xFFFu;
    const float v145 = t_124996 ? c_124992 : c_124988;
    const float v146 = v145 * c_125000;
    const uint32_t v147 = (i_141420 << 2);
    const float v148 = c_133220 + c_83708;
    const float v149 = LoadF(state, 133224 + v147);
    const float v150 = v149 * c_141436;
    const uint32_t v151 = (i_141416 << 2);
    const float v152 = Fma(v149, c_141428, v148);
    const float v153 = Fma(c_141432, v148, v150);
    StoreF(state, 133224 + v151, v152);
    const uint32_t v154 = i_141420 + 1;
    const uint32_t v155 = i_141416 + 1;
    const uint32_t v156 = v154 & 0x7FFu;
    const uint32_t v157 = v155 & 0x7FFu;
    const uint32_t v158 = (i_149636 << 2);
    const uint32_t v159 = (i_149640 << 2);
    const float v160 = LoadF(state, 141444 + v159);
    const float v161 = Fma(v160, c_149648, c_141440);
    StoreF(state, 141444 + v158, v161);
    const uint32_t v162 = i_149636 + 1;
    const uint32_t v163 = v162 & 0x7FFu;
    const float v164 = Fma(c_149652, v161, v160);
    const uint32_t v165 = i_149640 + 1;
    const uint32_t v166 = v165 & 0x7FFu;
    const uint32_t v167 = (i_153760 << 2);
    const float v168 = LoadF(state, 149660 + v167);
    const uint32_t v169 = (i_153756 << 2);
    const float v170 = Fma(c_153768, v168, c_149656);
    const float v171 = v170 + c_83708;
    StoreF(state, 149660 + v169, v171);
    const float v172 = Fma(c_153772, v171, v168);
    const float v173 = c_153776 + c_76464;
    const uint32_t v174 = i_153760 + 1;
    const uint32_t v175 = i_153756 + 1;
    const uint32_t v176 = v174 & 0x3FFu;
    const uint32_t v177 = v175 & 0x3FFu;
    const uint32_t v178 = (i_170164 << 2);
    const uint32_t v179 = i_170164 - i_170168;
    const uint32_t v180 = (v179 << 2) & 0x3FFCu;
    const float v181 = LoadF(state, 153780 + v180);
    const float v182 = v181 * c_170176;
    StoreF(state, 153780 + v178, v173);
    const uint32_t v183 = i_170164 + 1;
    const uint32_t v184 = v183 & 0xFFFu;
    const float v185 = c_170184 * c_170204;
    const float v187 = t_170200 ? c_170196 : c_170192;
    const float v188 = Fma(v187, c_170208, v185);
    const float v189 = c_178428 + c_83708;
    const uint32_t v190 = (i_186628 << 2);
    const uint32_t v191 = (i_186624 << 2);
    const float v192 = LoadF(state, 178432 + v190);
    const float v193 = Fma(v192, c_186636, v189);
    StoreF(state, 178432 + v191, v193);
    const float v194 = c_186644 * v192;
    const uint32_t v195 = i_186624 + 1;
    const uint32_t v196 = i_186628 + 1;
    const float v197 = Fma(c_186640, v189, v194);
    const uint32_t v198 = v195 & 0x7FFu;
    const uint32_t v199 = v196 & 0x7FFu;
    const uint32_t v200 = (i_194848 << 2);
    const uint32_t v201 = (i_194844 << 2);
    const float v202 = LoadF(state, 186652 + v200);
    const float v203 = Fma(c_194856, v202, c_186648);
    StoreF(state, 186652 + v201, v203);
    const uint32_t v204 = i_194844 + 1;
    const float v205 = Fma(v203, c_194860, v202);
    const uint32_t v206 = i_194848 + 1;
    const uint32_t v207 = v204 & 0x7FFu;
    const uint32_t v208 = v206 & 0x7FFu;
    const uint32_t v209 = (i_198968 << 2);
    const float v210 = c_198984 + c_76464;
    const float v211 = LoadF(state, 194868 + v209);
    const float v212 = Fma(c_198976, v211, c_194864);
    const uint32_t v213 = (i_198964 << 2);
    const float v214 = v212 + c_83708;
    StoreF(state, 194868 + v213, v214);
    const uint32_t v215 = i_198964 + 1;
    const uint32_t v216 = v215 & 0x3FFu;
    const float v217 = Fma(v214, c_198980, v211);
    const uint32_t v218 = i_198968 + 1;
    const uint32_t v219 = v218 & 0x3FFu;
    const float v221 = c_215412 * c_215392;
    const float v222 = c_215420 + c_170212;
    const float v223 = c_215420 - c_170212;
    const float v224 = t_215408 ? c_215404 : c_215400;
    const float v225 = Fma(c_215416, v224, v221);
    const float v226 = c_125004 + c_104356;
    const float v227 = c_125004 - c_104356;
    const float v228 = c_215396 + c_104336;
    const uint32_t v229 = i_215372 - i_215380;
    const uint32_t v230 = i_215372 - i_215376;
    const uint32_t v231 = (v229 << 2) & 0x3FFCu;
    const uint32_t v232 = (v230 << 2) & 0x3FFCu;
    const uint32_t v233 = (i_215372 << 2);
    const float v234 = LoadF(state, 198988 + v231);
    const float v235 = LoadF(state, 198988 + v232);
    const float v236 = v234 * c_215388;
    const float v237 = v235 * c_215384;
    const float v238 = v228 + v80;
    StoreF(state, 198988 + v233, v210);
    const uint32_t v239 = i_215372 + 1;
    const uint32_t v240 = v239 & 0xFFFu;
    const uint32_t v241 = (i_85760 << 2);
    const uint32_t v242 = (i_85764 << 2);
    const float v243 = LoadF(state, 83712 + v242);
    const float v244 = Fma(v243, c_85772, v222);
    const float v245 = v244 + c_83704;
    StoreF(state, 83712 + v241, v245);
    const float v246 = Fma(c_85776, v245, v243);
    const uint32_t v247 = i_85764 + 1;
    const uint32_t v248 = v247 & 0x1FFu;
    const uint32_t v249 = i_85760 + 1;
    const uint32_t v250 = v249 & 0x1FFu;
    const float v251 = LoadF(base, in2 + at);
    const uint32_t v252 = (i_106412 << 2);
    const float v253 = LoadF(state, 104360 + v252);
    const uint32_t v254 = (i_106408 << 2);
    const float v255 = Fma(v253, c_106420, v223);
    const float v256 = v255 + c_83704;
    StoreF(state, 104360 + v254, v256);
    const uint32_t v257 = i_106412 + 1;
    const uint32_t v258 = i_106408 + 1;
    const uint32_t v259 = v257 & 0x1FFu;
    const float v260 = Fma(v256, c_106424, v253);
    const uint32_t v261 = v258 & 0x1FFu;
    const float v262 = kOne - gain;
    const uint32_t v263 = (i_133204 << 2);
    const uint32_t v264 = (i_133200 << 2);
    const float v265 = LoadF(state, 125008 + v263);
    const float v266 = Fma(v265, c_133212, v226);
    const float v267 = v266 + c_83708;
    StoreF(state, 125008 + v264, v267);
    const uint32_t v268 = i_133204 + 1;
    const uint32_t v269 = v268 & 0x7FFu;
    const float v270 = Fma(v267, c_133216, v265);
    const uint32_t v271 = i_133200 + 1;
    const uint32_t v272 = v271 & 0x7FFu;
    const uint32_t v273 = (i_178412 << 2);
    const float v274 = LoadF(state, 170216 + v273);
    const float v275 = Fma(c_178420, v274, v227);
    const float v276 = v275 + c_83708;
    const uint32_t v277 = (i_178408 << 2);
    StoreF(state, 170216 + v277, v276);
    const float v278 = Fma(v276, c_178424, v274);
    const uint32_t v279 = i_178412 + 1;
    const uint32_t v280 = v279 & 0x7FFu;
    const uint32_t v281 = i_178408 + 1;
    const uint32_t v282 = v281 & 0x7FFu;
    const uint32_t v283 = (i_217476 << 2);
    const float v284 = LoadF(state, 215424 + v283);
    const uint32_t v285 = (i_217472 << 2);
    const float v286 = v284 * c_217484;
    const float v287 = Fma(v238, kTwo, v286);
    StoreF(state, 215424 + v285, v287);
    const float v288 = Fma(v287, c_217488, v284);
    const uint32_t v289 = i_217476 + 1;
    const uint32_t v290 = i_217472 + 1;
    const uint32_t v291 = v289 & 0x1FFu;
    const uint32_t v292 = v290 & 0x1FFu;
    const uint32_t v293 = (i_219548 << 2);
    const float v294 = c_219564 * gain;
    const float v295 = LoadF(state, 217496 + v293);
    const uint32_t v296 = (i_219544 << 2);
    const float v297 = Fma(c_219556, v295, c_217492);
    StoreF(state, 217496 + v296, v297);
    const float v298 = Fma(v262, v251, v294);
    StoreF(base, out + at, v298);
    const float v299 = Fma(v297, c_219560, v295);
    const uint32_t v300 = i_219544 + 1;
    const uint32_t v301 = i_219548 + 1;
    const uint32_t v302 = v301 & 0x1FFu;
    const uint32_t v303 = v300 & 0x1FFu;
    const float n_87860 = c_87856;
    const float n_87880 = c_87876;
    const float n_87908 = c_87904;
    const float n_104340 = c_104332;
    const float n_104344 = c_104340;
    const float n_108508 = c_108504;
    const float n_108528 = c_108524;
    const float n_108556 = c_108552;
    const float n_124988 = c_124980;
    const float n_124992 = c_124988;
    const float n_170192 = c_170184;
    const float n_170196 = c_170192;
    const float n_215400 = c_215392;
    const float n_215404 = c_215400;
    i_67660 = v17;
    c_67688 = v11;
    c_67692 = v13;
    c_67696 = v14;
    i_68212 = v26;
    i_68216 = v25;
    c_68232 = v24;
    i_76428 = v42;
    c_76456 = v35;
    c_76460 = v38;
    c_76464 = v40;
    i_77492 = v51;
    i_77496 = v50;
    c_77512 = v48;
    i_79564 = v60;
    i_79568 = v59;
    c_79584 = v56;
    i_83684 = v74;
    c_83704 = v69;
    c_83708 = v72;
    i_85760 = v250;
    i_85764 = v248;
    c_85780 = v246;
    i_87832 = v86;
    i_87836 = v84;
    c_87852 = v81;
    c_87856 = v82;
    c_87860 = n_87860;
    c_87872 = v89;
    c_87876 = v93;
    c_87880 = n_87880;
    c_87900 = v94;
    c_87904 = v98;
    c_87908 = n_87908;
    c_87924 = v99;
    i_104312 = v113;
    c_104332 = v110;
    c_104336 = v111;
    c_104340 = n_104340;
    c_104344 = n_104344;
    c_104356 = v102;
    i_106408 = v261;
    i_106412 = v259;
    c_106428 = v260;
    i_108480 = v121;
    i_108484 = v123;
    c_108500 = v120;
    c_108504 = v114;
    c_108508 = n_108508;
    c_108520 = v126;
    c_108524 = v129;
    c_108528 = n_108528;
    c_108548 = v131;
    c_108552 = v134;
    c_108556 = n_108556;
    c_108572 = v136;
    i_124960 = v143;
    c_124980 = v141;
    c_124988 = n_124988;
    c_124992 = n_124992;
    c_125004 = v146;
    i_133200 = v272;
    i_133204 = v269;
    c_133220 = v270;
    i_141416 = v157;
    i_141420 = v156;
    c_141440 = v153;
    i_149636 = v163;
    i_149640 = v166;
    c_149656 = v164;
    i_153756 = v177;
    i_153760 = v176;
    c_153776 = v172;
    i_170164 = v184;
    c_170184 = v182;
    c_170192 = n_170192;
    c_170196 = n_170196;
    c_170212 = v188;
    i_178408 = v282;
    i_178412 = v280;
    c_178428 = v278;
    i_186624 = v198;
    i_186628 = v199;
    c_186648 = v197;
    i_194844 = v207;
    i_194848 = v208;
    c_194864 = v205;
    i_198964 = v216;
    i_198968 = v219;
    c_198984 = v217;
    i_215372 = v240;
    c_215392 = v237;
    c_215396 = v236;
    c_215400 = n_215400;
    c_215404 = n_215404;
    c_215420 = v225;
    i_217472 = v292;
    i_217476 = v291;
    c_217492 = v288;
    i_219544 = v303;
    i_219548 = v302;
    c_219564 = v299;
    if (step > 0.0f) {
      if (gain < target)
        gain += step;
    } else if (step < 0.0f && gain > 0.0f) {
      gain += step;
    }
  }
  StoreU(state, 67660, i_67660);
  StoreF(state, 67688, c_67688);
  StoreF(state, 67692, c_67692);
  StoreF(state, 67696, c_67696);
  StoreU(state, 68212, i_68212);
  StoreU(state, 68216, i_68216);
  StoreF(state, 68232, c_68232);
  StoreU(state, 76428, i_76428);
  StoreF(state, 76456, c_76456);
  StoreF(state, 76460, c_76460);
  StoreF(state, 76464, c_76464);
  StoreU(state, 77492, i_77492);
  StoreU(state, 77496, i_77496);
  StoreF(state, 77512, c_77512);
  StoreU(state, 79564, i_79564);
  StoreU(state, 79568, i_79568);
  StoreF(state, 79584, c_79584);
  StoreU(state, 83684, i_83684);
  StoreF(state, 83704, c_83704);
  StoreF(state, 83708, c_83708);
  StoreU(state, 85760, i_85760);
  StoreU(state, 85764, i_85764);
  StoreF(state, 85780, c_85780);
  StoreU(state, 87832, i_87832);
  StoreU(state, 87836, i_87836);
  StoreF(state, 87852, c_87852);
  StoreF(state, 87856, c_87856);
  StoreF(state, 87860, c_87860);
  StoreF(state, 87872, c_87872);
  StoreF(state, 87876, c_87876);
  StoreF(state, 87880, c_87880);
  StoreF(state, 87900, c_87900);
  StoreF(state, 87904, c_87904);
  StoreF(state, 87908, c_87908);
  StoreF(state, 87924, c_87924);
  StoreU(state, 104312, i_104312);
  StoreF(state, 104332, c_104332);
  StoreF(state, 104336, c_104336);
  StoreF(state, 104340, c_104340);
  StoreF(state, 104344, c_104344);
  StoreF(state, 104356, c_104356);
  StoreU(state, 106408, i_106408);
  StoreU(state, 106412, i_106412);
  StoreF(state, 106428, c_106428);
  StoreU(state, 108480, i_108480);
  StoreU(state, 108484, i_108484);
  StoreF(state, 108500, c_108500);
  StoreF(state, 108504, c_108504);
  StoreF(state, 108508, c_108508);
  StoreF(state, 108520, c_108520);
  StoreF(state, 108524, c_108524);
  StoreF(state, 108528, c_108528);
  StoreF(state, 108548, c_108548);
  StoreF(state, 108552, c_108552);
  StoreF(state, 108556, c_108556);
  StoreF(state, 108572, c_108572);
  StoreU(state, 124960, i_124960);
  StoreF(state, 124980, c_124980);
  StoreF(state, 124988, c_124988);
  StoreF(state, 124992, c_124992);
  StoreF(state, 125004, c_125004);
  StoreU(state, 133200, i_133200);
  StoreU(state, 133204, i_133204);
  StoreF(state, 133220, c_133220);
  StoreU(state, 141416, i_141416);
  StoreU(state, 141420, i_141420);
  StoreF(state, 141440, c_141440);
  StoreU(state, 149636, i_149636);
  StoreU(state, 149640, i_149640);
  StoreF(state, 149656, c_149656);
  StoreU(state, 153756, i_153756);
  StoreU(state, 153760, i_153760);
  StoreF(state, 153776, c_153776);
  StoreU(state, 170164, i_170164);
  StoreF(state, 170184, c_170184);
  StoreF(state, 170192, c_170192);
  StoreF(state, 170196, c_170196);
  StoreF(state, 170212, c_170212);
  StoreU(state, 178408, i_178408);
  StoreU(state, 178412, i_178412);
  StoreF(state, 178428, c_178428);
  StoreU(state, 186624, i_186624);
  StoreU(state, 186628, i_186628);
  StoreF(state, 186648, c_186648);
  StoreU(state, 194844, i_194844);
  StoreU(state, 194848, i_194848);
  StoreF(state, 194864, c_194864);
  StoreU(state, 198964, i_198964);
  StoreU(state, 198968, i_198968);
  StoreF(state, 198984, c_198984);
  StoreU(state, 215372, i_215372);
  StoreF(state, 215392, c_215392);
  StoreF(state, 215396, c_215396);
  StoreF(state, 215400, c_215400);
  StoreF(state, 215404, c_215404);
  StoreF(state, 215420, c_215420);
  StoreU(state, 217472, i_217472);
  StoreU(state, 217476, i_217476);
  StoreF(state, 217492, c_217492);
  StoreU(state, 219544, i_219544);
  StoreU(state, 219548, i_219548);
  StoreF(state, 219564, c_219564);
  mark(out, n * 4);
  mark(state_ea + 67660, 40);
  mark(state_ea + 68212, 24);
  mark(state_ea + 76428, 40);
  mark(state_ea + 77492, 24);
  mark(state_ea + 79564, 24);
  mark(state_ea + 83684, 28);
  mark(state_ea + 85760, 24);
  mark(state_ea + 87832, 96);
  mark(state_ea + 104312, 48);
  mark(state_ea + 106408, 24);
  mark(state_ea + 108480, 96);
  mark(state_ea + 124960, 48);
  mark(state_ea + 133200, 24);
  mark(state_ea + 141416, 28);
  mark(state_ea + 149636, 24);
  mark(state_ea + 153756, 24);
  mark(state_ea + 170164, 52);
  mark(state_ea + 178408, 24);
  mark(state_ea + 186624, 28);
  mark(state_ea + 194844, 24);
  mark(state_ea + 198964, 24);
  mark(state_ea + 215372, 52);
  mark(state_ea + 217472, 24);
  mark(state_ea + 219544, 24);
  for (uint32_t k = 0; const Line &l : kLines) {
    const uint32_t from = first[k++], most = l.mask + 1;
    if (from + n <= most)
      mark(state_ea + l.at + from * 4, n * 4);
    else
      mark(state_ea + l.at, most * 4);
  }
}

}  // namespace fnxf_xiii::native_reverb
