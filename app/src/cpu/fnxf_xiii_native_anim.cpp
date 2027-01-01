// fnxf_xiii (2027-01-01, from FNXF XIII-2): the hooks of fnxf_xiii_native_anim.h: a key unpacked to a rotation, and between two rotations (3.7 ms of processor time a frame in
// Luxerion with what they called). The same bits as the generated functions: _claude/anim_0101, 3 million of each.
#include "fnxf_xiii_pch.h"

#include <rex/hook.h>

#include "fnxf_xiii_native_anim.h"

extern "C" REX_FUNC(sub_8292BA60) { fnxf_xiii::native_anim::UnpackRotation(ctx, base); }
extern "C" REX_FUNC(sub_82295FE8) { fnxf_xiii::native_anim::Slerp(ctx, base); }
