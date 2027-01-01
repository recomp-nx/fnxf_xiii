#!/usr/bin/env python3
"""fnxf_xiii (2026-10-23): the post-codegen passes of the Switch build, only those proven exact on this tree.

Each was checked the same way: the processed tree against a fresh codegen, line by line, every changed line turned
back into its original by the pass's own definition; and the new form against the old on AArch64 with the Switch
compiler and flags (qemu-aarch64):
  - vec_byteswap.py       guest vector byte reversals without the table lookup (66,563 sites) and the mask-table
                          shuffles as one TBL (4,751): every table row, 3.3M comparisons, 0 differences;
  - vperm_one_source.py   a vperm of one register as one TBL (1,525): every control byte in every lane, 0 differences;
  - float_loads.py        single-precision loads swapped in the vector unit (35,567; the load kept volatile, as every
                          guest load here): 16M loads, flush to zero off and on, 0 differences; the integer statement
                          it removes is never read again (checked over all 36,173 sites);
  - vsel_neon.py          vsel as one NEON bit select (3,022): 1M comparisons, 0 differences;
  - vec_neon_forms.py     (2026-10-24) vslw without simde's second count check (485), vupkd3d128 types 0 and 4 as
                          TBL / SXTL (887), the scaled vcsxwfp / vcuxwfp as one SCVTF #n (736): 124M comparisons
                          (every rounding mode, flush to zero off and on), 0 differences
                          (sdk/tests/vec_neon_forms_test.cpp);
  - store_cards.py        (2026-10-24, last) every guest store outside the stack also zeroes its 4 KB page's card
                          (131,243 scalar, 32,195 vector, 445 stwcx./stdcx., 36 dcbz; 134,950 stack stores left plain),
                          so Renut proves its cached vertex, index and texture copies by the cards instead of hashing
                          them again (fnxf_xiii_renut_store_cards). A card is a byte in the guest window's first MB, which
                          the game never uses: the game's own memory is written exactly as before. The host writers of
                          guest memory mark theirs too (the SDK's CRT hooks and file reads, fnxf_xiii_native_crt / _zlib /
                          _vmath, the memexport results); fnxf_xiii_renut_store_cards_verify=true hashes every copy the
                          cards prove and logs any that changed under clean cards ("[cards] ... marks none").
  - ro_constants.py and   (2026-12-21, from FNXF XIII-2's 2026-11-18 via fnxf_xiii_lr, where they run on the same
    ro_constants_cfg.py   generator's code) float and double loads from the image's read-only data as constants
                          (REX_RO_U32 / REX_RO_U64 / REX_RO_CFG_F32: the value on the Switch; the load compared with it
                          on the PC; REX_RO_CONSTANTS_OFF / REX_RO_CFG_OFF: the load), the second over the control-flow
                          graph (loop heads). They read the code generator's image dump, out/default_image.bin, which
                          build_switch.py has it write (REXGLUE_DUMP_IMAGE); without it they are skipped. Before, FF
                          XIII's tree had every float literal as a guest load, a byte swap and a conversion.
  - the passes TW2, FNXF XIII-2 and FNXF XIII-LR have (2026-12-23): guest_cas.py ... leaf_locals.py, inline_leaves.py,
                          inline_memcalls.py, vec_unaligned_loads.py, byte_loops.py, interlocked.py (see PASSES).
The other steps of tools/post_codegen.py are not run: they were written for an older layout of the generated code and
none has been checked on this one.

Every pass is idempotent; a second run changes nothing. Run on a fresh codegen (build_switch.py does).
  python tools/post_codegen_switch.py --gen app/generated/default [--force]

fnxf_xiii (2026-10-25): skipped when nothing changed since its last run: post_codegen_switch.stamp in the generated
folder holds what the tree looked like when the passes finished (the number of generated .cpp / .h files, the latest
modification time among them, their total size) and a hash of the pass scripts. A codegen that wrote any file, a
changed pass, or a file edited by hand runs them all again (on the whole tree: they are idempotent); --force always.
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys

TOOLS = os.path.dirname(os.path.abspath(__file__))
PASSES = [# fnxf_xiii (2026-12-23, from FNXF XIII-LR): the late passes' own forms out first, so every other pass sees the generator's
          # statements (each puts its forms back at the end, below)
          'split_stores.py --restore',  # fnxf_xiii (2027-01-01, from FNXF XIII-2): last in, first out
          'inline_leaves.py --restore',
          'interlocked.py --restore', 'byte_loops.py --restore', 'vec_unaligned_loads.py --restore',
          'dead_lr_stores.py --restore',  # fnxf_xiii (2026-12-19, from mf2_nx): the other passes see the generator's return-address stores
          'prefetch_ahead.py --restore',  # fnxf_xiii (2026-12-23, from FNXF XIII-LR): no other pass sees the prefetch statements (put in last)
          'vec_byteswap.py', 'vperm_one_source.py',
          'ro_constants.py',  # fnxf_xiii (2026-12-21, from FNXF XIII-2 via fnxf_xiii_lr): loads from the image's read-only data folded
          'float_loads.py', 'vsel_neon.py', 'vec_neon_forms.py',
          'guest_cas.py', 'msr_fences.py',
          # fnxf_xiii (2026-12-23, from FNXF XIII-LR): every bctrl site tagged (the census, only with REX_INDIRECT_CENSUS_ON), the
          # census's promotions (app/indirect_promotions.txt; absent: tagging only) applied; before direct_calls.py
          'indirect_calls.py',
          'direct_calls.py', 'pch_no_volatile.py', 'loop_barriers.py',
          'pch_cold_traps.py',  # fnxf_xiii (2026-12-23, from FNXF XIII-2's C-8): the trap helper out of line (app/cold_traps_off.txt: not)
          'loop_locals.py', 'leaf_locals.py',
          'ro_constants_cfg.py',  # fnxf_xiii (2026-12-21, from FNXF XIII-2 via fnxf_xiii_lr): the float constants behind a label (loop heads)
          # fnxf_xiii (2026-12-19, from mf2_nx): return-address stores nothing reads left out (REX_LR_DEAD; after direct_calls and
          # the locals where they run)
          'dead_lr_stores.py',
          'inline_leaves.py',  # fnxf_xiii (2026-12-23, from FNXF XIII-LR): tiny functions of other files as inline copies; before the cards
          'store_cards.py', 'inline_memcalls.py',
          # fnxf_xiii (2026-12-23, from FNXF XIII-LR): unaligned vector loads (lvlx / lvrx / vor) as one load, the compiler's inlined
          # byte loops (strcmp, strlen, memcmp, copies) eight bytes at a time, the interlocked loops (lwarx; addi; stwcx.) as
          # one exclusive pair. RENUT_VEC_UNALIGNED=0, FNXF_XIII_BYTE_LOOPS=0, FNXF_XIII_INTERLOCKED=0 in the environment leave them out.
          'vec_unaligned_loads.py', 'byte_loops.py', 'interlocked.py',
          'split_stores.py',  # fnxf_xiii (2027-01-01, from FNXF XIII-2): the state's record (rex/ppc/split.h)
          # fnxf_xiii (2026-12-23, from FNXF XIII-LR): the prefetch rules of app/config/prefetch_ahead.txt at their guest loads;
          # last, on the statements as the build compiles them. FNXF_XIII_PREFETCH_AHEAD=0 in the environment leaves them
          # out (CMake FNXF_XIII_PREFETCH_AHEAD OFF compiles them to nothing).
          'prefetch_ahead.py']
PROMOTIONS = os.path.join(os.path.dirname(TOOLS), 'app', 'indirect_promotions.txt')
# fnxf_xiii (2026-11-12): passes that take their paths as arguments instead of --gen (the pch, or the folder).
POSITIONAL = {'pch_no_volatile.py': lambda gen: [os.path.join(gen, f) for f in sorted(os.listdir(gen))
                                                 if f.endswith('_pch.h')],
              'loop_barriers.py': lambda gen: [gen],
              'direct_calls.py': lambda gen: ['--redo', '--gen', gen],
              # FF XIII's memcpy / memset (app/src/cpu/fnxf_xiii_native_crt.cpp)
              'inline_memcalls.py': lambda gen: ['--gen', gen, '--memcpy', 'auto,829715A0', '--memset', 'auto,82971500'],
              'pch_cold_traps.py': lambda gen: [os.path.join(gen, f) for f in sorted(os.listdir(gen))
                                                if f.endswith('_pch.h')],
              'indirect_calls.py': lambda gen: ['--gen', gen] + (['--promote', PROMOTIONS] if os.path.isfile(PROMOTIONS)
                                                                 else [])}


def hooks_hash():
    """fnxf_xiii (2026-11-12): direct_calls.py depends on the sources too: a new hook anywhere in the app or the SDK must
    run it again (else the generated code would keep calling around the hook). The hash of the set it reads."""
    sys.path.insert(0, TOOLS)
    import direct_calls
    return hashlib.sha256('\n'.join(sorted(direct_calls.hooked())).encode()).hexdigest()


STAMP = 'post_codegen_switch.stamp'
# fnxf_xiii (2026-12-21): the code generator's image dump (build_switch.py: REXGLUE_DUMP_IMAGE) and the XEX, for
# ro_constants.py and ro_constants_cfg.py (the main module's tree only)
RO_IMAGE = os.path.join(os.path.dirname(TOOLS), 'out', 'default_image.bin')
RO_XEX = os.path.join(os.path.dirname(TOOLS), 'app', 'assets', 'default.xex')
RO_PASSES = ('ro_constants.py', 'ro_constants_cfg.py')


def ro_args(gen, p):
    """The arguments of a read-only constants pass, or None: skipped (not the main module's tree, or no image dump)."""
    if os.path.basename(os.path.normpath(gen)) != 'default' or not os.path.isfile(RO_IMAGE):
        return None
    args = ['--gen', gen, '--image', RO_IMAGE] + (['--xex', RO_XEX] if os.path.isfile(RO_XEX) else [])
    # floats and doubles only, as FNXF XIII-2 and fnxf_xiii_lr run it (ro_constants_cfg.py folds only those anyway)
    return args + (['--no-ints'] if p == 'ro_constants.py' else [])


def tree_state(gen):
    """The generated .cpp / .h files: count, latest modification time (ns), total size."""
    count = size = latest = 0
    with os.scandir(gen) as it:
        for e in it:
            if e.is_file() and e.name.endswith(('.cpp', '.h')):
                st = e.stat()
                count += 1
                size += st.st_size
                latest = max(latest, st.st_mtime_ns)
    return {'files': count, 'latest_mtime_ns': latest, 'bytes': size}


def tree_snapshot(gen):
    """fnxf_xiii (2026-12-20, from mf2_nx's of 2026-12-14): every generated .cpp / .h file's content hash and times,
    taken before the passes."""
    snap = {}
    with os.scandir(gen) as it:
        for e in it:
            if e.is_file() and e.name.endswith(('.cpp', '.h')):
                st = e.stat()
                with open(e.path, 'rb') as f:
                    snap[e.path] = (hashlib.sha256(f.read()).digest(), st.st_atime_ns, st.st_mtime_ns)
    return snap


def give_times_back(snap):
    """fnxf_xiii (2026-12-20, from mf2_nx's of 2026-12-14): a file the passes left with the content it had before them
    gets its old times back. inline_leaves.py (--restore at the start, its copies again at the end), edge_census.py,
    the late steps' --restore and others write a file twice to the same content: the new time alone made the Switch build
    compile all of the game's code after any change of the hooked set (in mf2_nx 252 of 252 files, about 30 minutes,
    for some 13 files really changed). A file with its old content and old time is the file the last build compiled;
    any other keeps its new time."""
    kept = 0
    for path, (digest, atime, mtime) in snap.items():
        try:
            st = os.stat(path)
            if st.st_mtime_ns == mtime:
                continue
            with open(path, 'rb') as f:
                if hashlib.sha256(f.read()).digest() != digest:
                    continue
            os.utime(path, ns=(atime, mtime))
            kept += 1
        except OSError:
            continue
    return kept


def scripts_hash():
    h = hashlib.sha256()
    # fnxf_xiii (2026-12-19, from mf2_nx): a pass may carry arguments ('dead_lr_stores.py --restore'): its script's name
    for name in sorted(set(p.split()[0] for p in PASSES) | {os.path.basename(__file__), 'guest_values.py'}):
        with open(os.path.join(TOOLS, name), 'rb') as f:
            h.update(name.encode() + b'\0' + f.read())
    # fnxf_xiii (2026-12-21): the image dump the read-only constants come from, by its content (build_switch.py writes it
    # again at every codegen; another one runs the passes again, the same one does not)
    if os.path.isfile(RO_IMAGE):
        with open(RO_IMAGE, 'rb') as f:
            h.update(b'ro_image\0' + hashlib.sha256(f.read()).digest())
    # fnxf_xiii (2026-12-23): the prefetch rules and their switch (a changed rule runs the passes again)
    rules = os.path.join(os.path.dirname(TOOLS), 'app', 'config', 'prefetch_ahead.txt')
    if os.path.isfile(rules):
        with open(rules, 'rb') as f:
            h.update(f.read())
    h.update(b'prefetch_ahead_off' if os.environ.get('FNXF_XIII_PREFETCH_AHEAD', '1') == '0' else b'')
    # fnxf_xiii (2026-12-23): the promotions, and the other passes' environment switches (only a value other than the default)
    if os.path.isfile(PROMOTIONS):
        with open(PROMOTIONS, 'rb') as f:
            h.update(b'promotions' + f.read())
    for name, default in (('RENUT_VEC_UNALIGNED', '1'), ('RENUT_VEC_SPLAT_LOAD', '1'), ('RENUT_BYTE_LOOPS', '1'),
                          ('FNXF_XIII_BYTE_LOOPS', '1'), ('RENUT_INTERLOCKED', '1'), ('FNXF_XIII_INTERLOCKED', '1'),
                          ('RENUT_MEMCALLS_AUTO', '1'), ('RENUT_MEMCALLS_MAX', '256')):
        value = os.environ.get(name, default)
        if value != default:
            h.update(('%s=%s' % (name, value)).encode())
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--gen', required=True)
    ap.add_argument('--force', action='store_true', help='run the passes even when the stamp says nothing changed')
    a = ap.parse_args()
    stamp_path = os.path.join(a.gen, STAMP)
    want = {'scripts': scripts_hash(), 'hooks': hooks_hash(), 'tree': tree_state(a.gen)}
    if not a.force and os.path.isfile(stamp_path):
        try:
            with open(stamp_path, encoding='utf-8') as f:
                have = json.load(f)
        except (OSError, ValueError):
            have = None
        if have == want:
            print('post_codegen_switch: up to date (nothing generated or changed since the last run; --force to run)')
            return
    # A run that stops half way must not leave a stamp saying it finished.
    if os.path.isfile(stamp_path):
        os.remove(stamp_path)
    snap = tree_snapshot(a.gen)  # fnxf_xiii (2026-12-23): see give_times_back
    ro_ran = False
    for p in PASSES:
        parts = p.split()  # fnxf_xiii (2026-12-19): the script, then its own arguments
        args = POSITIONAL[parts[0]](a.gen) if parts[0] in POSITIONAL else ['--gen', a.gen] + parts[1:]
        if parts[0] in RO_PASSES:
            args = ro_args(a.gen, parts[0])
            if args is None:
                print('post_codegen_switch: %s skipped (not the main module, or no %s)' % (parts[0], RO_IMAGE))
                continue
            ro_ran = True
        r = subprocess.run([sys.executable, os.path.join(TOOLS, parts[0])] + args)
        if r.returncode != 0:
            give_times_back(snap)
            sys.exit('post_codegen_switch: %s failed (%d)' % (p, r.returncode))
    print('post_codegen_switch: %d files written to the same content got their old times back' % give_times_back(snap))
    # The generated pch must have every pass's definitions (a pass that rewrote the code without its macro breaks the
    # build only much later).
    pchs = [f for f in os.listdir(a.gen) if f.endswith('_pch.h')]
    pch = open(os.path.join(a.gen, pchs[0]), encoding='utf-8').read()
    for macro in ('REX_BSWAP128', 'REX_SHUFFLE_TABLE', 'REX_VPERM1', 'REX_LOAD_F32', 'REX_VSEL', 'REX_SLLV31',
                  'REX_CVT_SCALED', 'REX_VUPKD3D_COLOR', 'REX_CARD', 'REX_GUEST_VOLATILE', 'REX_LOOP_BARRIER',
                  'REX_LOOP_LOCAL', 'REX_LEAF_LOCAL', 'REX_MEMCPY_CONST', 'REX_MSR_FENCE', 'REX_LR_DEAD', 'REX_TRAP_ATTR') + (
                      ('REX_RO_U32', 'REX_RO_CFG_F32') if ro_ran else ()):
        if '#define ' + macro not in pch and '#define ' + macro + '(' not in pch:
            sys.exit('post_codegen_switch: the pch has no %s after the passes' % macro)
    with open(stamp_path, 'w', encoding='utf-8') as f:
        json.dump({'scripts': want['scripts'], 'hooks': want['hooks'], 'tree': tree_state(a.gen)}, f)
    print('post_codegen_switch: done (%s)' % ', '.join(PASSES))


if __name__ == '__main__':
    main()
