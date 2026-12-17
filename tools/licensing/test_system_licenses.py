import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
spec=importlib.util.spec_from_file_location('gate',Path(__file__).with_name('check_system_licenses.py'))
gate=importlib.util.module_from_spec(spec);spec.loader.exec_module(gate)
class PolicyTest(unittest.TestCase):
    def test_expressions(self):
        for expression in ('MIT','Apache-2.0 OR GPL-2.0-or-later','(MIT OR MPL-2.0) AND BSD-3-Clause','Apache-2.0 WITH LLVM-exception'):
            self.assertTrue(gate.allowed_expression(expression),expression)
        for expression in ('MIT AND GPL-2.0-only','AGPL-3.0-only','LGPL-2.1-or-later','MPL-2.0','MIT OR','MIT;GPL','(MIT','Unknown','GPL-3.0-only WITH GCC-exception-3.1','MIT WITH Fictional-exception','GPL-3.0-only WITH LLVM-exception'):
            self.assertFalse(gate.allowed_expression(expression),expression)
        self.assertTrue(gate.allowed_expression('GPL-3.0-only WITH GCC-exception-3.1',True))
        self.assertFalse(gate.allowed_expression('GPL-2.0-only WITH GCC-exception-3.1',True))
    def test_nested_and_bare_notices(self):
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'test.c'
            for text in ('/* SPDX-License-Identifier: MIT */\n/* Mozilla Public License v2 */',
                         '/* GNU General Public License */',
                         '/* This Source Code Form is subject to the terms of the Mozilla Public\n * License, v. 2.0. If a copy of the MPL was not distributed */',
                         '/* SPDX-License-Identifier: GPL-3.0-only WITH GCC-exception-3.1 */'):
                path.write_text(text);self.assertIsNotNone(gate.inspect(path,{},[]))
            path.write_text('/* SPDX-License-Identifier: Apache-2.0 OR GPL-2.0-or-later */\nint x;')
            self.assertIsNone(gate.inspect(path,{},[]))
    def test_llvm_banner_does_not_hide_other_notices(self):
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'llvm.h'
            banner='|* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception        *|\n'
            path.write_text(banner)
            self.assertIsNone(gate.inspect(path,{},[]))
            path.write_text(banner+'/* Mozilla Public License v2 */')
            self.assertIsNotNone(gate.inspect(path,{},[]))
            path.write_text('|* SPDX-License-Identifier: GPL-3.0-only        *|\n')
            self.assertIsNotNone(gate.inspect(path,{},[]))
            path.write_text('|* SPDX-License-Identifier: MIT *| unknown\n')
            self.assertIsNotNone(gate.inspect(path,{},[]))
    def test_review_requires_unchanged_hash(self):
        import hashlib
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'dual.c';path.write_text('/* MIT OR GPL; reviewed alternative */')
            review={hashlib.sha256(path.read_bytes()).hexdigest():{'selected':'MIT'}}
            self.assertIsNone(gate.inspect(path,review,[]))
            path.write_text(path.read_text()+'\n/* changed upstream */')
            self.assertIsNotNone(gate.inspect(path,review,[]))
    def test_reviewed_gcc_header_requires_hash_and_toolchain_scope(self):
        import hashlib
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);path=root/'stdarg.h'
            path.write_text('/* GNU General Public License; special header exception */')
            review={hashlib.sha256(path.read_bytes()).hexdigest():{'selected':'LicenseRef-GCC-Header-Exception'}}
            self.assertIsNotNone(gate.inspect(path,review,[]))
            self.assertIsNone(gate.inspect(path,review,[root]))
            path.write_text(path.read_text()+'\n/* changed */')
            self.assertIsNotNone(gate.inspect(path,review,[root]))
        self.assertFalse(gate.allowed_expression('GPL-2.0-or-later WITH LicenseRef-GCC-Header-Exception',True))
        self.assertTrue(gate.allowed_expression('curl AND ISC AND BSD-3-Clause'))

    def scan_archive(self, root):
        return subprocess.run(
            [sys.executable, gate.__file__, '--archive-source-root', str(root)],
            env={**os.environ, 'PATH': ''}, text=True, capture_output=True,
        )

    def test_archive_scans_nested_sources_without_git(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            nested = root / 'nested sources'
            nested.mkdir()
            source = nested / 'source.H'
            source.write_text('/* SPDX-License-Identifier: MIT */\n')
            (root / 'README.txt').write_text('SPDX-License-Identifier: GPL-3.0-only\n')
            result = self.scan_archive(root)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('1 files, 0 violations', result.stdout)

            source.write_text('/* SPDX-License-Identifier: GPL-3.0-only */\n')
            result = self.scan_archive(root)
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn('1 files, 1 violations', result.stdout)
            self.assertIn('source.H: prohibited', result.stdout)

    def test_archive_rejects_symbolic_links(self):
        with tempfile.TemporaryDirectory() as directory:
            scratch = Path(directory)
            root = scratch / 'archive'
            root.mkdir()
            external = scratch / 'external'
            external.mkdir()
            source = external / 'forbidden.h'
            source.write_text('/* SPDX-License-Identifier: GPL-3.0-only */\n')
            for target, name in [(source, 'file.h'), (external, 'subdir')]:
                link = root / name
                try:
                    link.symlink_to(target, target_is_directory=target.is_dir())
                except (NotImplementedError, OSError) as error:
                    self.skipTest(f'Symbolic links unavailable: {error}')
                result = self.scan_archive(root)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('Symbolic link in archive source tree', result.stderr)
                self.assertEqual(result.stdout, '')
                link.unlink()


if __name__=='__main__':unittest.main()
