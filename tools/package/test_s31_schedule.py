"""Check staging and restoration without compiling or writing a real LLVM checkout."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from build_wamrc import S31_MODEL, ToolError, s31_schedule


class ScheduleOverlayTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.cpu = self.root / 'llvm/lib/Target/RISCV/RISCVProcessors.td'
        self.cpu.parent.mkdir(parents=True)
        self.original = b'// pinned processor definitions\r\n'
        self.cpu.write_bytes(self.original)
        pristine = patch('build_wamrc.subprocess.check_output',
                         return_value=self.original.replace(b'\r\n', b'\n'))
        pristine.start()
        self.addCleanup(pristine.stop)

    def test_restore_on_compiler_failure(self):
        with self.assertRaisesRegex(RuntimeError, 'compile failed'):
            with s31_schedule(self.root):
                self.assertEqual(self.cpu.read_bytes(), self.original + b'\n' + S31_MODEL.read_bytes())
                raise RuntimeError('compile failed')
        self.assertEqual(self.cpu.read_bytes(), self.original)

    def test_reject_local_change(self):
        self.cpu.write_bytes(b'local change')
        with self.assertRaises(ToolError), s31_schedule(self.root):
            self.fail('compiler must not start')
        self.assertEqual(self.cpu.read_bytes(), b'local change')

    def test_preserve_concurrent_edit(self):
        with self.assertRaises(ToolError), s31_schedule(self.root):
            self.cpu.write_bytes(b'edited during build')
        self.assertEqual(self.cpu.read_bytes(), b'edited during build')


if __name__ == '__main__':
    unittest.main()
