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


def instructions(args, work, wasm, features):
    obj = work / 'test.o'
    subprocess.run([args.wamrc, '--target=riscv32', '--target-abi=ilp32f',
                    '--cpu=generic-rv32', '--cpu-features=+m,+a,+f,+c' + features,
                    '--opt-level=3', '--size-level=3', '--format=object', '-o', obj, wasm],
                   stdout=subprocess.DEVNULL, check=True)
    listing = subprocess.check_output([args.objdump, '-d', '-M', 'max,no-aliases', obj],
                                      text=True)
    return re.findall(r'^\s*[0-9a-f]+:\s+[0-9a-f]+\s+(\S+)', listing, re.M)


def check_saturating_conversions(args, work, wasm):
    recipes = json.loads((Path(__file__).resolve().parents[2] /
                          'config/aot-targets.json').read_text())
    compile_source(args.clang, """
        int s(float x) { return __builtin_wasm_trunc_saturate_s_i32_f32(x); }
        unsigned u(float x) { return __builtin_wasm_trunc_saturate_u_i32_f32(x); }
    """, wasm, '-mnontrapping-fptoint')
    for board in ('esp32s31', 'esp32p4'):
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
    args = parser.parse_args()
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
        check_saturating_conversions(args, work, wasm)
    print('RV32 PIE/Zbb and saturating conversion instruction selection passed')


if __name__ == '__main__':
    main()
