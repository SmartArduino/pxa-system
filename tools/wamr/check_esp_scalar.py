#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check ESP RISC-V AOT instruction selection using wamrc, Clang and objdump."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile


def compile_source(clang, source, wasm, *flags):
    subprocess.run([clang, '--target=wasm32', '-O2', '-nostdlib', *flags, '-Wl,--no-entry',
                    '-Wl,--export-all', '-x', 'c', '-', '-o', wasm],
                   input=source, text=True, check=True)


def instructions(args, work, wasm, features='', *, recipe=None):
    features = features.replace('xesppie', args.extension)
    obj = work / 'test.o'
    flags = (['--target=' + recipe['cpu'], *recipe['flags']] if recipe else
             ['--target=riscv32', '--target-abi=ilp32f', '--cpu=generic-rv32',
              '--cpu-features=+m,+a,+f,+c' + features, '--opt-level=3', '--size-level=3'])
    subprocess.run([args.wamrc, *flags, '--format=object', '-o', obj, wasm],
                   stdout=subprocess.DEVNULL, check=True)
    listing = subprocess.check_output([args.objdump, '-d', '-M', 'max,no-aliases', obj],
                                      text=True)
    return re.findall(r'^\s*[0-9a-f]+:\s+[0-9a-f]+\s+(\S+)', listing, re.M)


def check_stack_usage(args, work, wasm, recipe):
    # A missing LLVM StackUsageFile silently breaks native stack sizing.
    stack = work / 'usage.su'
    stack.unlink(missing_ok=True)
    subprocess.run([args.wamrc, '--target=' + recipe['cpu'], *recipe['flags'],
                    '--stack-bounds-checks=1', '--stack-usage=' + str(stack),
                    '-o', work / 'probe.aot', wasm], check=True, stdout=subprocess.DEVNULL)
    assert re.search(r'aot_func#\d+\t[1-9]\d*\tstatic', stack.read_text()), args.board


def check_s31_scheduler(args, work, wasm, recipe):
    # The CPU name alone also matches compilers built with the older model.
    # Compare code generation to both explicit settings without pinning a
    # particular register assignment or instruction order across LLVM updates.
    compile_source(args.clang, """
        unsigned mix(const unsigned *a, unsigned x, unsigned y, unsigned n) {
            for (unsigned i = 0; i < n; ++i) {
                x += (a[i] ^ y) * (x | 1);
                y = __builtin_rotateleft32(y + a[i + 1], 7) ^ x;
            }
            return x + y;
        }
    """, wasm)

    def schedule(setting):
        flags = [f + setting if f.startswith('--cpu-features=') else f
                 for f in recipe['flags']]
        return instructions(args, work, wasm, recipe=dict(recipe, flags=flags))

    enabled = schedule(',+use-postra-scheduler')
    disabled = schedule(',-use-postra-scheduler')
    assert enabled != disabled, 'probe no longer distinguishes S31 post-RA scheduling'
    assert schedule('') == enabled, 'expected S31 post-RA scheduling by default'


def check_scaled_indices(args, work, wasm, recipes):
    compile_source(args.clang, """
        unsigned add2(unsigned b, unsigned x) { return b + ((x & 511) << 1); }
        unsigned add4(unsigned b, unsigned x) { return b + ((x & 15) << 2); }
        unsigned add8(unsigned b, unsigned x) { return b + ((x & 7) << 3); }
        unsigned sub4(unsigned b, unsigned x) { return b - ((x & 15) << 2); }
        unsigned low(unsigned x) { return __builtin_bswap32(x) & 65535; }
    """, wasm)
    ops = ('sh1add', 'sh2add', 'sh3add', 'esp.subx4', 'rev8')
    board = args.board
    listing = instructions(args, work, wasm, recipe=recipes[board])
    assert all(listing.count(op) == 1 for op in ops), (board, listing)
    enabled = ',+zba,+zbb,+xesppie'
    for flags, expected in [(enabled, (1, 1, 1, 1, 1)),
                            (enabled + ',-zba', (0, 0, 0, 1, 1)),
                            (enabled + ',-zbb,-xesppie', (1, 1, 1, 0, 0)),
                            ('', (0, 0, 0, 0, 0))]:
        listing = instructions(args, work, wasm, flags)
        actual = tuple(listing.count(op) for op in ops)
        assert actual == expected, (flags, actual, expected)
    compile_source(args.clang, """
        unsigned half(unsigned b, unsigned x) { return b + ((x & 65535) << 3); }
        unsigned high(unsigned b, unsigned x) { return b + ((x << 2) & 0xffffffc0u); }
        unsigned wrong_scale(unsigned b, unsigned x) { return b - ((x & 31) << 3); }
        unsigned mixed(unsigned x, unsigned y) {
            return ((x >> 24) | ((x >> 8) & 0xff0000)) ^ ((y >> 8) & 0xffff00);
        }
        unsigned wrong_mask(unsigned x) {
            return ((x >> 24) | ((x >> 8) & 0xff0000)) ^ ((x >> 8) & 0xfffe00);
        }
    """, wasm)
    listing = instructions(args, work, wasm, enabled)
    assert listing.count('sh3add') == 1 and listing.count('sh2add') == 1, listing
    assert all(op not in listing for op in ('esp.subx2', 'esp.subx4', 'rev8')), listing


def check_saturating_conversions(args, work, wasm, recipes):
    compile_source(args.clang, """
        int s(float x) { return __builtin_wasm_trunc_saturate_s_i32_f32(x); }
        unsigned u(float x) { return __builtin_wasm_trunc_saturate_u_i32_f32(x); }
    """, wasm, '-mnontrapping-fptoint')
    board = args.board
    recipe = recipes[board]
    flags = ['--target=' + recipe['cpu'], *recipe['flags']]
    obj = work / (board + '.o')
    subprocess.run([args.wamrc, *flags, '--format=object', '-o', obj, wasm],
                   check=True, stdout=subprocess.DEVNULL)
    listing = subprocess.check_output([args.objdump, '-d', '-M', 'max,no-aliases', obj],
                                      text=True)
    functions = re.split(r'^\s*[0-9a-f]+ <[^>]+>:\s*$', listing, flags=re.M)
    for op in ('fcvt.w.s', 'fcvt.wu.s'):
        conversion = re.compile(r'\t' + re.escape(op) + r'\s+[^\n]+,rtz\b')
        assert any(conversion.search(body) and 'feq.s' in body for body in functions), (board, op)
    assert 'fle.s' not in listing and 'flt.s' not in listing, board

    def optimized_ir(features, abi='ilp32f', options=('--opt-level=3',)):
        features = features.replace('xesppie', args.extension)
        ir = work / 'probe.ll'
        subprocess.run([args.wamrc, '--target=riscv32', '--cpu=generic-rv32',
                        '--cpu-features=' + features, '--target-abi=' + abi, *options,
                        '--format=llvmir-opt', '-o', ir, wasm], check=True, stdout=subprocess.DEVNULL)
        return ir.read_text()

    for features, abi in (('+m,+a,+f,+c,+xesppie,-xesppie', 'ilp32f'),
                          ('+m,+a,+c,+xesppie', 'ilp32')):
        ir = optimized_ir(features, abi)
        assert 'llvm.fptosi.sat' not in ir and 'llvm.fptoui.sat' not in ir, features
    for options in (('--opt-level=0',), ('--enable-indirect-mode',),
                    ('--disable-llvm-intrinsics',), ('--xip',)):
        ir = optimized_ir('+m,+a,+f,+c,+xesppie', options=options)
        assert 'llvm.fptosi.sat' not in ir and 'llvm.fptoui.sat' not in ir, options
    compile_source(args.clang, """
        int s(float x) { return __builtin_wasm_trunc_s_i32_f32(x); }
        unsigned u(float x) { return __builtin_wasm_trunc_u_i32_f32(x); }
    """, wasm)
    ir = optimized_ir('+m,+a,+f,+c,+xesppie')
    bodies = re.findall(r'^define [^\n]+\{\n(.*?)^}', ir, re.M | re.S)
    for op in ('fptosi', 'fptoui'):
        assert any(op + ' float' in body and '@aot_set_exception_with_id' in body
                   for body in bodies), op


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('wamrc', 'clang', 'objdump'):
        parser.add_argument('--' + name, required=True)
    parser.add_argument('--wamrc-esp32s31', required=True)
    args = parser.parse_args()
    check_backend(args, 'esp32p4', 'xesppie', args.wamrc)
    # Query the compiled MC tables, not just the source revision. An unknown
    # CPU otherwise only produces a warning and falls back to generic RV32.
    model = subprocess.check_output([args.wamrc_esp32s31, '--pxa-sched-model'], text=True).strip()
    assert model == 'esp32s31-pxa', model
    check_backend(args, 'esp32s31', 'xespv', args.wamrc_esp32s31)


def check_backend(args, board, extension, compiler):
    args = argparse.Namespace(board=board, extension=extension, wamrc=compiler,
                              clang=args.clang, objdump=args.objdump)
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        wasm = work / 'test.wasm'
        compile_source(args.clang, """
            unsigned sub2(unsigned a, unsigned b) { return a - (b << 1); }
            unsigned sub4(unsigned a, unsigned b) { return a - (b << 2); }
            unsigned swap(unsigned a) { return __builtin_bswap32(a); }
            unsigned swap_high(unsigned a) { return __builtin_bswap32(a) >> 16; }
        """, wasm)
        ops = ('esp.subx2', 'esp.subx4', 'rev8')
        for flags, expected in [('', (0, 0, 0)), (',+zbb', (0, 0, 2)),
                                (',+xesppie', (1, 1, 0)), (',+xesppie,+zbb', (1, 1, 2)),
                                (',+xesppie,-xesppie,+zbb', (0, 0, 2))]:
            listing = instructions(args, work, wasm, flags)
            actual = tuple(listing.count(op) for op in ops)
            assert actual == expected, (flags, actual, expected)
        compile_source(args.clang, """
            unsigned baseline(unsigned x) { return __builtin_popcount(x); }
            __attribute__((export_name("__wamr_rv32_zbb_count"), noinline))
            unsigned variant(unsigned x) { return __builtin_popcount(x); }
        """, wasm)
        assert instructions(args, work, wasm, '').count('cpop') == 1
        # A second input in the rotate/XOR expansion is not a byte swap.
        compile_source(args.clang, """
            unsigned mixed(unsigned x, unsigned y) {
                return __builtin_rotateleft32(x, 24) ^
                       (((__builtin_rotateleft32(x, 16) ^ y) >> 8) & 0x00ff00ff);
            }
            unsigned wrong_scale(unsigned x, unsigned y) { return x - (y << 3); }
            unsigned mixed_high(unsigned x, unsigned y) {
                return (__builtin_rotateleft32(x, 24) >> 16) ^ (((x << 16) ^ y) >> 24);
            }
            unsigned wrong_shift(unsigned x) {
                return (__builtin_rotateleft32(x, 24) >> 15) ^ (((x << 16) ^ x) >> 24);
            }
        """, wasm)
        listing = instructions(args, work, wasm, ',+xesppie,+zbb')
        assert all(op not in listing for op in ops), listing
        recipes = json.loads((Path(__file__).resolve().parents[2] /
                              'config/aot-targets.json').read_text())
        if board == 'esp32s31':
            recipe = recipes[board]
            check_s31_scheduler(args, work, wasm, recipe)
            for cpu in ('esp32s31', 'esp32s31-pxa'):
                variant = dict(recipe, flags=['--cpu=' + cpu if f.startswith('--cpu=') else f
                                              for f in recipe['flags']])
                check_stack_usage(args, work, wasm, variant)
                check_scaled_indices(args, work, wasm, {board: variant})
                check_saturating_conversions(args, work, wasm, {board: variant})
        else:
            check_scaled_indices(args, work, wasm, recipes)
            check_saturating_conversions(args, work, wasm, recipes)
    print(board, 'RV32 Zba/ESP/Zbb and saturating conversion instruction selection passed')


if __name__ == '__main__':
    main()
