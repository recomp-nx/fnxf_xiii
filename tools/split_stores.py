#!/usr/bin/env python3
"""fnxf_xiii (2026-12-31, from fnxf_xiii_lr): the generated code's part of the split (NOTES.md, rex/ppc/split.h).

The game's drawing half runs on a thread of its own on a second window of the game's memory, whose heap and data are a copy.
A store of the drawing has to reach both copies. The stores that mark a store card do it in their macros (tools/store_cards.py:
REX_THROUGH in the _C and _CB forms); here the others outside the stack:
    REX_STORE_U32(ctx.r3.u32 + 0, x);      ->  REX_STORE_U32_T(...)          (its card is a later store's: store_cards.py's groups)
    REX_CARD(ea), simde_mm_store_si128((simde__m128i*)REX_RAW_ADDR(ea), v);  ->  REX_VEC_STORE_C(simde_mm_store_si128, (simde__m128i*), ea, v);
    REX_CARD(ea), memset((void*)REX_RAW_ADDR(ea), 0, 128);                   ->  the same, and REX_THROUGH(ea, 128);
and in the functions of the D3D device (826C1A90-826DFC08), their inlined copies too, a line after the prologue: the main thread, come here while the
drawing still runs, waits for it first (REX_SPLIT_DEVICE).
Runs after store_cards.py, byte_loops.py and interlocked.py. Idempotent; --restore takes it out (before the other passes).
  python tools/split_stores.py --gen app/generated [--restore] [--check]
"""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import store_cards as sc

PLAIN = re.compile(r'\b(REX_STORE_(?:D_)?U(?:8|16|32|64))\(')
VEC = re.compile(r'^(\s*)REX_CARD\(ea\), (simde_mm_store_\w+)\((\([\w ]+\*\))REX_RAW_ADDR\(ea\), (.*)\);(\s*)$')
VEC_BACK = re.compile(r'REX_VEC_STORE_C\((simde_mm_store_\w+), (\([\w ]+\*\)), ea, (.*)\);(\s*)$', re.M)
DCBZ = re.compile(r'^(\s*)(REX_CARD\(ea\), memset\(\(void\*\)REX_RAW_ADDR\(ea\), 0, (32|128)\);)(\s*)$')
# (the second form: a caller's file's own copy of a tiny function, tools/inline_leaves.py)
FUNC = re.compile(r'^(?:DEFINE_REX_FUNC\(|static inline void inl_)sub_([0-9A-F]{8})(?:\) \{|\(PPCContext)')
THROUGH = re.compile(r' REX_THROUGH\(ea, \d+\);')
DEVICE = '\tREX_SPLIT_DEVICE();\n'
# ( its stores may be to the device: they mark its lines for the renderer's capture)
STORES = '\tREX_DEVICE_STORES();\n'
# The engine's own that write shader constants straight into the device.
DEVICE_MORE = (
    0x82993F38, 0x82994418, 0x829943D0, 0x82994930)
# And those that write its fetch constants (found in the two recordings of whole frames).
DEVICE_WRITERS = ()
# And those that write the shader constants without Direct3D (found by their code: a mask shifted into place and added to the device's first two words):
# their stores go to the record of the state in the device's place (rex/ppc/split.h).
RECORD_WRITERS = (
    0x823DBCB0, 0x823DC940, 0x823DCBA0, 0x82466610, 0x82466728, 0x82466B80, 0x82467488, 0x824DF370, 0x824DF410, 0x824DF498,
    0x824DF500, 0x824DF5A0, 0x825C4738, 0x825C64D8, 0x825C6970, 0x825C7070, 0x825D3DA0, 0x827B15E0, 0x827B19F8, 0x827C4620,
    0x827C9C50, 0x827C9D40, 0x827C9DC0, 0x827D24C8, 0x827D2610, 0x827E41D8, 0x827E4A18, 0x827E53C8, 0x827E5888, 0x827E5B30,
    0x827E5CD8)
RECORD = '\tREX_RECORD_STORES();\n'
# The engine's own notes of what it set in the device last (82C0BDF0 .. 82C0BEA0, 82C0D320 .. 82C0DC00): what is there is not set again. The functions that write
# them and come to Direct3D: the main thread waits for the drawing at their beginning (and in the writers of the record above), not only in Direct3D. Else
# the update clears a note, the drawing writes its own over it, and the update then empties the device: the next draw had no shader (black frames).
NOTES = (
    0x821F13B0, 0x821F1430, 0x821F1488, 0x821F1510, 0x821F5378, 0x821FF0E0, 0x822048F8, 0x822B3E98, 0x822B4810, 0x82312C90,
    0x823D8760, 0x823DCBA0, 0x82408288, 0x82466C20, 0x82466CA8, 0x82466D08, 0x82466D68, 0x82466DD8, 0x82466E48, 0x82466EC8,
    0x824670C8, 0x82467488, 0x82472518, 0x82496AC8, 0x824A11A0, 0x824A6A70, 0x824B5220, 0x824CE018, 0x824CE090, 0x824CE210,
    0x824DD5B8, 0x824DD678, 0x824DD848, 0x824DD8F8, 0x824DD978, 0x824DDA78, 0x824DE518, 0x824DEE80, 0x824DEED0, 0x824DEEE0,
    0x824DF098, 0x824DFB50, 0x824DFDB0, 0x824E00A0, 0x824E01F8, 0x824E4970, 0x824E4AA0, 0x8254F498, 0x82550F80, 0x8258B108,
    0x8258F7B8, 0x825A1450, 0x825B8358, 0x825BC478, 0x825C0C80, 0x825C12D0, 0x825C2F08, 0x825C3AB8, 0x825C4068, 0x825C4738,
    0x825C64D8, 0x825C6970, 0x825C7070, 0x825C7BD8, 0x825CC7E0, 0x825D3DA0, 0x82724198, 0x82724A68, 0x82724B90, 0x82725D28,
    0x827262E0, 0x82726348, 0x82726390, 0x82726680, 0x8272C678, 0x8272D020, 0x8272D3D8, 0x8274E710, 0x827635B8, 0x827686B0,
    0x82769E80, 0x8277D810, 0x827B0DC0, 0x827B0FD0, 0x827B11B8, 0x827B19F8, 0x827B2148, 0x827B2358, 0x827B2730, 0x827B3EF0,
    0x827B4580, 0x827B4898, 0x827B4B40, 0x827B4DE0, 0x827B5028, 0x827B5290, 0x827B5958, 0x827B6808, 0x827B6D40, 0x827B7708,
    0x827B7B90, 0x827BA550, 0x827BA5B0, 0x827BA5D0, 0x827BB070, 0x827BB118, 0x827BB2A0, 0x827BB4A8, 0x827BB540, 0x827BB848,
    0x827BBB90, 0x827BBE78, 0x827BC650, 0x827BCC28, 0x827BD0F0, 0x827BD770, 0x827BDCA8, 0x827BE6F8, 0x827BEF10, 0x827BF8B0,
    0x827C00D0, 0x827C0810, 0x827C1030, 0x827C1550, 0x827C2280, 0x827C2770, 0x827C2AE0, 0x827C9388, 0x827D25C0, 0x827D2698,
    0x827D2D40, 0x827D2F48, 0x827D2FB8, 0x827D3068, 0x827D30A0, 0x827D30D0, 0x827D3120, 0x827D3150, 0x827D3180, 0x827D3198,
    0x827D31D8, 0x827D3218, 0x827D3238, 0x827D3278, 0x827D32A8, 0x827D32C8, 0x827D3300, 0x827D3338, 0x827D3370, 0x827D3390,
    0x827D33B8, 0x827D33F8, 0x827D3438, 0x827D3458, 0x827D3470, 0x827D3488, 0x827D34C0, 0x827D3788, 0x827D38A0, 0x827D38F0,
    0x827D3988, 0x827D42C0, 0x827D6040, 0x827D6458, 0x827D7978, 0x827D8EB8, 0x827DBA98, 0x827DFDE0, 0x827DFE08, 0x827DFE30,
    0x827E0798, 0x827E25C8, 0x827E4908, 0x827E5680, 0x827E5888, 0x827E5B30, 0x827E5DB8, 0x827E66C8, 0x827E8890, 0x827EED48,
    0x827F03E8, 0x827F0AC8, 0x827F35B8, 0x827FB400, 0x827FE120, 0x827FE310, 0x827FE518, 0x82801860, 0x828019D0, 0x82804088,
    0x82805E90, 0x828070E8, 0x82807818, 0x82807990, 0x82807FD8, 0x82808E48, 0x8280EEB0, 0x82810898, 0x82815620, 0x828191C0,
    0x8281A530, 0x8281A6C8, 0x8281F028, 0x8281FDC0, 0x82836BB0, 0x82880E90, 0x82881318, 0x82881650, 0x82881E38, 0x82882550,
    0x82882C68, 0x82882FE8, 0x82912270, 0x829124B0, 0x829125E0, 0x82913800, 0x82913920, 0x82913F70, 0x82916810, 0x82919378,
    0x82919D18, 0x8296E280, 0x82A0B470, 0x82A0C020, 0x82A0C6F0, 0x82A0CBC8, 0x82A0D9C8, 0x82A0DD30, 0x82A0E6B8, 0x82A0ECC8,
    0x82A0F660, 0x82A100C8, 0x82A106D8, 0x82A109B0, 0x82A115C8, 0x82A11860, 0x82A12618, 0x82A134A0, 0x82A15308, 0x82A15848,
    0x82A15AA8, 0x82A15E68, 0x82A16258, 0x82A16970, 0x82A16C58, 0x82A16E90)
NOTES_MORE = (0x82466B20, 0x827D2758, 0x827D27E8, 0x827D2D88, 0x827D3558, 0x827D37E0)
JOIN = '\tREX_SPLIT_JOIN();\n'
# Those of them that change a texture's fetch constant (they read it first): the loads of its words are the record's too. By the word's place in the
# device (0x480 to 0x77F), or every load where the code works the place out itself.
RECORD_READERS = ()
RECORD_READERS_ALL = (
    0x82466610, 0x82466728, 0x82466B80, 0x82467488, 0x827B19F8, 0x827C4620, 0x827D24C8, 0x827D2610)
LOAD = re.compile(r'\bREX_LOAD_(U(?:8|16|32|64))\((?!ctx\.r1\.)([^()]*)\)')


def record_load(m, every):
    at = re.search(r'\+ (\d+)$', m.group(2))
    if not every and not (at and 0x480 <= int(at.group(1)) < 0x780):
        return m.group(0)
    return 'REX_LOAD_%s_R(%s)' % (m.group(1), m.group(2))
DEVICE_BEGIN, DEVICE_END = 0x826C1A90, 0x826DFC08


def restore_text(text):
    text = re.sub(r'\b(REX_STORE_(?:D_)?U(?:8|16|32|64))_T\(', r'\1(', text)
    text = VEC_BACK.sub(r'REX_CARD(ea), \1(\2REX_RAW_ADDR(ea), \3);\4', text)
    return THROUGH.sub('', text).replace(DEVICE, '').replace(STORES, '').replace(RECORD, '').replace(JOIN, '').replace('8_R(', '8(').replace('16_R(', '16(').replace('32_R(', '32(').replace('64_R(', '64(')


def convert(text, counts):
    lines = text.split('\n')
    out = []
    device = writer = record = in_record = every = join = False
    for k, line in enumerate(lines):
        m = FUNC.match(line)
        if m:
            address = int(m.group(1), 16)
            device = DEVICE_BEGIN <= address < DEVICE_END or address in DEVICE_MORE
            device = writer = device or address in DEVICE_WRITERS
            record = address in RECORD_WRITERS
            in_record = address in RECORD_READERS or address in RECORD_READERS_ALL
            every = address in RECORD_READERS_ALL
            join = not device and (record or address in NOTES or address in NOTES_MORE)
        if in_record and 'REX_LOAD_U' in line and not sc.INSN.match(line):
            line = LOAD.sub(lambda m: record_load(m, every), line)
        if sc.INSN.match(line):
            out.append(line)
            continue
        if 'REX_CARD(ea), ' in line:
            v, z = VEC.match(line), DCBZ.match(line)
            if v:
                out.append('%sREX_VEC_STORE_C(%s, %s, ea, %s);%s' % v.groups())
                counts['vector'] += 1
            elif z:
                out.append('%s%s REX_THROUGH(ea, %s);%s' % (z.group(1), z.group(2), z.group(3), z.group(4)))
                counts['dcbz'] += 1
            else:
                sys.exit('ERROR (post-codegen patch): split_stores: a card in a form not known: %s' % line.strip()[:200])
            continue
        if 'simde_mm_store_si128((simde__m128i*)REX_RAW_ADDR(' in line and not sc.stack_ea(lines, k):
            sys.exit('ERROR (post-codegen patch): split_stores: a vector store without a card outside the stack: %s' % line.strip()[:200])
        parts, pos = [], 0
        for m in PLAIN.finditer(line):
            if sc.stack_arg(sc.first_arg(line, m.end()), lines, k):
                counts['stack'] += 1
                continue
            parts += [line[pos:m.start()], m.group(1) + '_T(']
            pos = m.end()
            counts['plain'] += 1
        out.append(''.join(parts) + line[pos:])
        if join and line.strip() == 'REX_FUNC_PROLOGUE();':
            out.append(JOIN.rstrip('\n'))
            counts['join'] += 1
            join = False
        if writer and line.strip() == 'REX_FUNC_PROLOGUE();':
            if device:
                out.append(DEVICE.rstrip('\n'))
                counts['device'] += 1
            out.append(STORES.rstrip('\n'))
            device = writer = False
        elif record and line.strip() == 'REX_FUNC_PROLOGUE();':
            out.append(RECORD.rstrip('\n'))
            counts['record'] += 1
            record = False
    return '\n'.join(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', required=True)
    ap.add_argument('--restore', action='store_true')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    counts = dict.fromkeys(('plain', 'vector', 'dcbz', 'stack', 'device', 'record', 'join'), 0)
    changed = 0
    for path in sc.files(a.gen):
        text = open(path, encoding='utf-8').read()
        new = restore_text(text)
        if not a.restore:
            new = convert(new, counts)
        if new != text:
            changed += 1
            if not a.check:
                open(path, 'w', encoding='utf-8', newline='\n').write(new)
    print('split_stores: %s, %d files changed%s' % (', '.join('%s %d' % x for x in counts.items()), changed, ' (check)' if a.check else ''))
    if not a.restore and not a.check and not counts['plain']:
        sys.exit('ERROR (post-codegen patch): split_stores: no store found')


if __name__ == '__main__':
    main()
