from __future__ import annotations

import hashlib
import io
import json
import os
from pathlib import Path
import platform
import struct
import subprocess
import sys
import tarfile
import tempfile
import tracemalloc
import unittest
from unittest.mock import patch

from .build import resource_inputs
from .common import ToolError, digest, identity
from .distribution import extract, fetch, verify_manifest
from .project import Project, SDK_ROOT, TARGETS, aot_flags, esp32s31_compiler, resolve_tools, sdk_identity


class DevelopmentToolsTest(unittest.TestCase):
    def test_cli_build_and_reuse_the_same_separate_outputs(self):
        from . import cli
        from types import SimpleNamespace
        project = SimpleNamespace(path=Path('demo'), app_id='pxa-demo')
        args = cli.parser().parse_args(['build', 'demo', '--target', 'esp32s3,esp32p4,wasm'])
        with patch.object(cli, 'build') as build, patch.object(cli, 'existing_build') as check:
            cli.build_variants(project, args)
            calls = [c.kwargs for c in build.call_args_list]
            self.assertEqual([k['targets'] for k in calls], [['esp32s3'], ['esp32p4'], ['wasm']])
            self.assertEqual([k['aot_only'] for k in calls], [True, True, False])
            self.assertFalse(any(k['allow_universal'] for k in calls))
            outputs = [k['output'] for k in calls]
            self.assertEqual(len(set(outputs)), 3)
            args.check_existing = True
            cli.build_variants(project, args)
            self.assertEqual([c.kwargs['output'] for c in check.call_args_list], outputs)
            args.check_existing, args.allow_universal = False, True
            cli.build_variants(project, args)
            self.assertEqual(build.call_count, 4)
            self.assertEqual(build.call_args.kwargs['targets'], ['esp32s3','esp32p4','wasm'])
            self.assertFalse(build.call_args.kwargs['aot_only'])
            self.assertTrue(build.call_args.kwargs['allow_universal'])

    def test_direct_build_rejects_accidental_combined_outputs(self):
        from .build import build
        with self.assertRaisesRegex(ToolError, 'one native target'):
            build(None, targets=('esp32s3', 'esp32p4'))
        with self.assertRaisesRegex(ToolError, 'one native target'):
            build(None, targets=('esp32s3',), aot_only=False)

    @unittest.skipUnless(sys.platform.startswith('linux') and platform.machine() == 'x86_64',
                         'Linux x64 source SDK bootstrap')
    def test_offline_source_toolchain_uses_only_the_pinned_wamrc(self):
        recipe = json.loads((SDK_ROOT / 'config/wamr.json').read_text())
        patch_key = subprocess.check_output(
            [sys.executable, SDK_ROOT / 'tools/wamr/metadata.py', 'compiler_patch_key'],
            text=True,
        ).strip()
        with tempfile.TemporaryDirectory() as folder:
            cache = Path(folder)
            sdk = cache / 'sdk'
            sdk.mkdir()
            (sdk / 'tools').symlink_to(SDK_ROOT / 'tools', target_is_directory=True)
            (sdk / 'config').symlink_to(SDK_ROOT / 'config', target_is_directory=True)
            wasi = cache / 'wasi'
            (wasi / 'bin').mkdir(parents=True)
            (wasi / 'bin/clang++').touch()
            env = {'PATH': os.defpath, 'PYTHON': sys.executable, 'WASI_SDK_DIR': str(wasi),
                   'PXA_WAMR_CACHE_DIR': str(cache)}
            with patch.dict(os.environ, env, clear=True):
                prefix = f"wamrc-build-{recipe['commit']}"
                suffix = f"llvm-{recipe['llvm']['commit']}"
                pinned = cache / f"{prefix}-{patch_key}-{suffix}" / 'wamrc'
                stale = cache / f"{prefix}-different-patches-{suffix}" / 'wamrc'
                stale.parent.mkdir()
                stale.touch(mode=0o755)
                with self.assertRaisesRegex(ToolError, 'Offline: pinned wamrc'):
                    resolve_tools(sdk, offline=True)
                pinned.parent.mkdir()
                pinned.touch(mode=0o755)
                self.assertEqual(resolve_tools(sdk, offline=True), (wasi, pinned))

    def test_unicode_project_names_do_not_share_an_implicit_application_id(self):
        from .cli import init_project
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            ids = []
            for name in ['贪吃蛇', '俄罗斯方块', '猫咪game', '狗狗game']:
                project = root / name
                init_project(project, None)
                metadata = json.loads((project / 'package.json').read_text())
                self.assertEqual(metadata['name'], name)
                self.assertLessEqual(len(metadata['id']), 64)
                ids.append(metadata['id'])
            self.assertEqual(len(set(ids)), 4)
            clone = root / 'another-folder/贪吃蛇'
            init_project(clone, None)
            self.assertEqual(json.loads((clone / 'package.json').read_text())['id'], ids[0])
            explicit = root / '自定义'
            init_project(explicit, 'existing-game')
            self.assertEqual(json.loads((explicit / 'package.json').read_text())['id'], 'existing-game')

    def test_extension_sdk_change_invalidates_sdk_identity(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / 'VERSION').write_text('0.6.0')
            header = root / 'extensions/peripherals/sdk/include/pxa-ext/peripherals.hpp'
            header.parent.mkdir(parents=True)
            header.write_text('// first contract')
            before = sdk_identity(root)
            header.write_text('// updated contract')
            self.assertNotEqual(before['digest'], sdk_identity(root)['digest'])

    def test_native_stack_checks_are_opt_in_and_part_of_the_aot_recipe(self):
        for target in ('esp32s3', 'esp32s31', 'simulator'):
            self.assertEqual(aot_flags({}, target), TARGETS[target][2])
            for enabled in (False, True):
                flags = aot_flags({'build': {'native_stack_checks': enabled}}, target)
                self.assertEqual([f for f in flags if f.startswith('--stack-bounds-checks=')],
                                 ['--stack-bounds-checks=' + str(int(enabled))])
            self.assertNotEqual(identity(aot_flags({'build': {'native_stack_checks': True}}, target)),
                                identity(aot_flags({'build': {'native_stack_checks': False}}, target)))
        for invalid in (None, 1, 'true', []):
            with self.assertRaises(ToolError):
                aot_flags({'build': {'native_stack_checks': invalid}}, 'esp32s3')

    def test_s31_uses_the_pinned_esp_backend(self):
        pin = json.loads((SDK_ROOT / 'config/wamr.json').read_text())['llvm_esp32s31']
        flags = aot_flags({}, 'esp32s31')
        self.assertIn('--cpu=' + pin['schedule_cpu'], flags)
        self.assertIn('--opt-level=2', flags)
        self.assertIn('--target-abi=ilp32f', flags)
        self.assertIn('--cpu-features=+unaligned-scalar-mem,-zcmt,-xesploop', flags)
        with patch.dict(os.environ, {'WAMRC_ESP32S31': sys.executable}):
            version = 'LLVM ' + pin['version']
            with patch('pxa_tools.project.command', side_effect=[version, pin['commit'], pin['schedule_cpu']]):
                self.assertEqual(esp32s31_compiler(SDK_ROOT, offline=True), Path(sys.executable).resolve())
            for output in (['LLVM 18.1.2'], [version, '0' * 40], [version, pin['commit'], 'generic-rv32']):
                with patch('pxa_tools.project.command', side_effect=output), self.assertRaises(ToolError):
                    esp32s31_compiler(SDK_ROOT, offline=True)

    def test_p4_aot_uses_the_v32_hardware_baseline(self):
        recipes = json.loads((SDK_ROOT / 'config/aot-targets.json').read_text())
        self.assertEqual(recipes['esp32p4']['minimum_revision'], 3.2)
        self.assertEqual(TARGETS['esp32p4'][:2], ('esp32-p4', 'riscv32'))
        flags = aot_flags({}, 'esp32p4')
        self.assertIn('--target-abi=ilp32f', flags)
        cpu_flags = next(flag.split('=', 1)[1] for flag in flags if flag.startswith('--cpu-features='))
        self.assertTrue({'+zba', '+zbb', '+zbs', '+zcb', '+fast-unaligned-access', '+xesppie'}
                        .issubset(cpu_flags.split(',')))

    def test_debug_aot_keeps_abi_and_safety_with_a_separate_cache_recipe(self):
        for target in TARGETS:
            if target == 'wasm':
                continue
            for checks in (False, True):
                metadata = {'build': {'native_stack_checks': checks}}
                release = aot_flags(metadata, target)
                debug = aot_flags(metadata, target, debug=True)
                self.assertEqual([f for f in debug if not f.startswith('--opt-level=')],
                                 [f for f in release if not f.startswith('--opt-level=')])
                if target in ('simulator', 'windows-simulator'):
                    self.assertIn('--opt-level=0', debug)
                    self.assertNotEqual(identity(debug), identity(release))
                else:
                    self.assertEqual(debug, release)

    def test_resource_cache_tracks_sources_outside_resource_directories(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / 'image.index8').write_bytes(b'\x01')
            (root / 'resources.json').write_text(json.dumps({'assets': [
                {'kind': 'index8', 'path': 'assets/image.pxr', 'source': 'image.index8', 'width': 1, 'height': 1}]}))
            before = identity(resource_inputs(root))
            (root / 'image.index8').write_bytes(b'\x02')
            self.assertNotEqual(before, identity(resource_inputs(root)))

    def test_distribution_rejects_path_and_link_escape(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            for name, link in [('../escape', None), ('link', '../../escape')]:
                archive = root / 'bad.tar.gz'
                with tarfile.open(archive, 'w:gz') as tar:
                    member = tarfile.TarInfo(name)
                    if link:
                        member.type = tarfile.SYMTYPE
                        member.linkname = link
                    tar.addfile(member)
                with self.assertRaises((ToolError, tarfile.FilterError)):
                    extract(archive, root / 'install')
            self.assertFalse((root.parent / 'escape').exists())

    def test_offline_rejects_network_before_connecting(self):
        with tempfile.TemporaryDirectory() as td:
            with self.assertRaises(ToolError):
                fetch('https://example.invalid/data', Path(td) / 'result', offline=True)

    def test_distribution_signature_detects_changed_manifest(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / 'config').mkdir()
            private = root / 'private.pem'
            public = root / 'config/release-public.pem'
            manifest = root / 'distribution.json'
            signature = root / 'distribution.json.sig'
            manifest.write_text('{"schema":"pxa-distribution-1","version":"0.3.0"}')
            subprocess.run(['openssl', 'genpkey', '-algorithm', 'EC', '-pkeyopt',
                            'ec_paramgen_curve:P-256', '-out', str(private)], check=True, capture_output=True)
            subprocess.run(['openssl', 'pkey', '-in', str(private), '-pubout', '-out', str(public)],
                           check=True, capture_output=True)
            subprocess.run(['openssl', 'dgst', '-sha256', '-sign', str(private),
                            '-out', str(signature), str(manifest)], check=True, capture_output=True)
            self.assertEqual(verify_manifest(manifest, signature, root=root)['version'], '0.3.0')
            manifest.write_text('{"schema":"pxa-distribution-1","version":"0.3.1"}')
            with self.assertRaises(ToolError):
                verify_manifest(manifest, signature, root=root)

    def test_duplicate_components_are_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / 'package.json').write_text(json.dumps({'id': 'example', 'components': [{'id': 'main'}, {'id': 'main'}]}))
            with self.assertRaises(ToolError):
                Project.open(root)

    def test_container_encoder_streams_large_files_and_detects_mutation(self):
        sys.path.insert(0, str(SDK_ROOT / 'tools/package'))
        from build_pxa_container import encode_payload, CHUNK_SIZE
        from build_package_manifest import PackageError
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            path = root / 'large.bin'
            with path.open('wb') as stream:
                for _ in range(1024):
                    stream.write(bytes(CHUNK_SIZE))
            record = ('large.bin', path.stat().st_size, bytes.fromhex(digest(path)))
            with tempfile.TemporaryFile() as output:
                tracemalloc.start()
                encode_payload(root, [record], output, 0)
                _, peak = tracemalloc.get_traced_memory()
                tracemalloc.stop()
                self.assertLess(peak, 512 * 1024)
                output.seek(0)
                self.assertEqual(struct.unpack('<HHIQ', output.read(16))[2], 1024)
            path.write_bytes(b'changed')
            with tempfile.TemporaryFile() as output, self.assertRaises(PackageError):
                encode_payload(root, [record], output, 0)


if __name__ == '__main__':
    unittest.main()
