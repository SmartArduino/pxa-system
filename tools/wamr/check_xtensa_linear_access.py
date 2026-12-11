#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check ESP32-S3 scalar Wasm loads and stores against the SDK target recipe."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile


SDK = Path(__file__).resolve().parents[2]
SOURCE = ''.join(f"""
    {ty} get_{tag}(const void *p) {{
        {ty} value;
        __builtin_memcpy(&value, p, sizeof(value));
        return value;
    }}
    void put_{tag}(void *p, {ty} value) {{
        __builtin_memcpy(p, &value, sizeof(value));
    }}
""" for tag, ty in [('h', 'unsigned short'), ('w', 'unsigned'), ('f', 'float')])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for tool in ('wamrc', 'clang', 'objdump'):
        parser.add_argument('--' + tool, required=True)
    args = parser.parse_args()
    recipe = json.loads((SDK / 'config/aot-targets.json').read_text())['esp32s3']
    flags = ['--target=' + recipe['cpu'], *recipe['flags']]
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        wasm = work / 'probe.wasm'
        for mode, linker_flags in (
            ('private', []),
            ('imported', ['-Wl,--import-memory']),
            ('shared', ['-matomics', '-mbulk-memory', '-Wl,--shared-memory',
                        '-Wl,--max-memory=131072']),
        ):
            subprocess.run([args.clang, '--target=wasm32', '-O2', '-nostdlib',
                            '-Wl,--no-entry', '-Wl,--export-all', *linker_flags,
                            '-x', 'c', '-', '-o', wasm], input=SOURCE, text=True, check=True)
            for cpu in ('esp32s3', 'esp32s2'):
                target = ['--cpu=' + cpu if f.startswith('--cpu=') else f for f in flags]
                ir = work / 'probe.ll'
                subprocess.run([args.wamrc, *target, '--format=llvmir-opt',
                                '-o', ir, wasm], check=True, stdout=subprocess.DEVNULL)
                bodies = re.findall(r'^define [^\n]+\{\n(.*?)^}', ir.read_text(), re.M | re.S)
                functions = [body for body in bodies if 'asm sideeffect' in body]
                if mode != 'private' or cpu != 'esp32s3':
                    assert not functions, (mode, cpu)
                    continue
                ops = sorted(re.findall(r'asm sideeffect "(\w+)', '\n'.join(functions)))
                assert ops == ['l16ui', 'l32i', 'l32i', 's16i', 's32i', 's32i'], ops
                for body in functions:
                    assert 'br i1' in body and '@aot_set_exception_with_id' in body, body
                obj = work / 'probe.o'
                subprocess.run([args.wamrc, *target, '--format=object', '-o', obj, wasm],
                               check=True, stdout=subprocess.DEVNULL)
                asm = subprocess.check_output([args.objdump, '-d', obj], text=True)
                for op in ('l16ui', 'l32i', 's16i', 's32i'):
                    assert re.search(r'\t' + op + r'(?:\.n)?\s', asm), op
    print('ESP32-S3 scalar linear-memory instruction selection passed')


if __name__ == '__main__':
    main()
