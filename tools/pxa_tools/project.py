from __future__ import annotations

from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import subprocess
import sys

from .common import ToolError, atomic_json, command, digest, executable, identity


SDK_ROOT = Path(__file__).resolve().parents[2]
ID_PATTERN = re.compile(r'[a-z][a-z0-9._-]{0,63}')
TARGETS = {name: (value['target'], value['cpu'], value['flags'])
           for name, value in json.loads((SDK_ROOT / 'config/aot-targets.json').read_text()).items()}


def aot_flags(metadata: dict, target: str, *, debug=False) -> list[str]:
    """Apply optional per-app safety instrumentation to the target recipe."""
    flags = list(TARGETS[target][2])
    if debug and target in ('simulator', 'windows-simulator'):
        # Desktop iteration can trade native code size for compilation time.
        # Keep device recipes and every ABI/safety/code-model flag intact.
        flags = [flag for flag in flags if not flag.startswith('--opt-level=')]
        flags.append('--opt-level=0')
    build = metadata.get('build', {})
    if 'native_stack_checks' in build:
        checks = build['native_stack_checks']
        if type(checks) is not bool:
            raise ToolError('build.native_stack_checks must be a boolean')
        flags = [flag for flag in flags if not flag.startswith('--stack-bounds-checks=')]
        flags.append('--stack-bounds-checks=' + str(int(checks)))
    return flags



def installed_sdk(release, *, root=SDK_ROOT):
    """Find pinned SDKs installed by either the standalone CLI or Agent Kit."""
    if not isinstance(release,str) or not re.fullmatch(r'\d+\.\d+\.\d+(?:-[a-zA-Z0-9.-]+)?',release):
        raise ToolError('Invalid SDK release in pxa.lock; preserve the lock for inspection')
    from .distribution import data_root
    agent_data = (os.environ.get('LOCALAPPDATA') if os.name == 'nt' else os.environ.get('XDG_DATA_HOME')) or Path.home()/'.local/share'
    agent = Path(os.environ.get('PXA_AGENT_HOME') or Path(agent_data)/'pxa-agent').expanduser()
    candidates = [data_root()/'releases'/release,root.parent/release,agent/'sdks'/release]
    launcher = 'bin/pxa.cmd' if os.name == 'nt' else 'bin/pxa'
    for selected in candidates:
        version = selected/'VERSION'
        if (selected/launcher).is_file() and version.is_file() and version.read_text().strip() == release:
            return selected.resolve()
    raise ToolError(f'Locked SDK {release} is missing; run pxa sdk install {release}. The project lock was retained.')


def sdk_identity(root: Path) -> dict:
    files = sorted([*root.glob('sdk/guest-cpp/include/**/*.hpp'),
                    *root.glob('sdk/guest-cpp/src/*.cpp'), *root.glob('sdk/cmake/*.cmake'),
                    *root.glob('sdk/cmake/*.c'),
                    *root.glob('spec/draft/pxa-*.json'), *root.glob('tools/pxa_tools/*.py'),
                    *root.glob('tools/package/*.py'), *root.glob('config/*.json'), *root.glob('sdk/guest-c/include/*.h')])
    files = sorted(set(files) | {p for p in (root / 'tools/i18n').rglob('*')
                                if p.is_file() and '__pycache__' not in p.parts}
                   | {p for p in (root / 'extensions').rglob('*')
                      if p.is_file() and '__pycache__' not in p.parts
                      and p.suffix in ('.h', '.hpp', '.cmake', '.json')}
                   | set(root.glob('config/*.pem')) | set(root.glob('bin/pxa*')))
    return {'release': (root / 'VERSION').read_text().strip(),
            'digest': identity(sorted((p.relative_to(root).as_posix(), digest(p)) for p in files))}


@dataclass(frozen=True)
class Project:
    path: Path
    metadata: dict
    components: tuple[dict, ...]

    @classmethod
    def open(cls, path: Path):
        path = path.resolve()
        try:
            data = json.loads((path / 'package.json').read_text())
        except (OSError, ValueError) as error:
            raise ToolError(f'Cannot read {path / "package.json"}: {error}') from error
        if not isinstance(data, dict) or not isinstance(data.get('id'), str) or not ID_PATTERN.fullmatch(data['id']):
            raise ToolError('package.json: invalid application id')
        build = data.get('build', {})
        if not isinstance(build, dict) or build.get('system', 'cmake') != 'cmake':
            raise ToolError('The C++ development tool requires a CMake project')
        aot_flags(data, 'simulator')
        component_metadata = data.get('components', [{'id': 'main', 'kind': 'ui'}])
        if not isinstance(component_metadata, list):
            raise ToolError('components must be an array')
        components = tuple(component_metadata)
        if not components or any(not isinstance(c, dict) or not isinstance(c.get('id'), str) or not ID_PATTERN.fullmatch(c['id']) for c in components):
            raise ToolError('Invalid component ids')
        if len({c['id'] for c in components}) != len(components):
            raise ToolError('Duplicate component ids')
        return cls(path, data, components)

    @property
    def app_id(self):
        return self.metadata['id']


def resolve_tools(root: Path, *, offline=False) -> tuple[Path, Path]:
    bundled = Path(os.environ.get('WASI_SDK_DIR', root / 'toolchains/wasi-sdk'))
    if bundled.is_dir():
        wasi = bundled
    else:
        if os.name == 'nt':
            raise ToolError('Set WASI_SDK_DIR to the extracted Windows WASI SDK, or install the Windows DevKit')
        env = os.environ.copy()
        env['PYTHON'] = sys.executable
        if offline:
            env['PXA_WASI_SDK_AUTO_DOWNLOAD'] = '0'
        wasi = Path(command(['bash', root / 'tools/package/resolve_wasi_sdk.sh'], env=env, capture=True))
    wamrc = Path(os.environ['WAMRC']) if 'WAMRC' in os.environ else executable(root / 'bin/wamrc')
    if not wamrc.is_file():
        bootstrap = ([sys.executable, root / 'tools/package/build_wamrc.py'] if os.name == 'nt'
                     else ['bash', root / 'tools/package/build_wamrc.sh'])
        if offline:
            if 'WAMRC' in os.environ:
                raise ToolError(f'Offline: configured WAMRC is missing at {wamrc}')
            if not bootstrap[1].is_file():
                raise ToolError('Offline: wamrc is not installed')
            bootstrap.append('--cached-only')
        wamrc = Path(command(bootstrap, capture=True))
    if not executable(wasi / 'bin/clang++').is_file() or not wamrc.is_file():
        raise ToolError('Incomplete PXA toolchain')
    return wasi.resolve(), wamrc.resolve()


def esp32s31_compiler(root: Path, *, offline=False) -> Path:
    """Resolve the separately pinned RV32 compiler without changing Xtensa or P4."""
    override = os.environ.get('WAMRC_ESP32S31')
    compiler = Path(override) if override else executable(root / 'bin/wamrc-esp32s31')
    if not compiler.is_file():
        bootstrap = root / 'tools/package/build_wamrc.py'
        if override or not bootstrap.is_file():
            raise ToolError(f'Missing ESP32-S31 compiler: {compiler}')
        args = [sys.executable, bootstrap, '--esp32s31']
        if offline:
            args.append('--cached-only')
        # A first LLVM build can take many minutes. Stream its stderr while
        # keeping stdout reserved for the path consumed by the package tool.
        result = subprocess.run(args, text=True, stdout=subprocess.PIPE)
        if result.returncode:
            raise ToolError('Failed to prepare the ESP32-S31 compiler')
        compiler = Path(result.stdout.strip())
    # LLVM merely warns on an unknown CPU and may silently emit generic RV32.
    pin = json.loads((root / 'config/wamr.json').read_text())['llvm_esp32s31']
    version = pin['version']
    if not compiler.is_file() or command([compiler, '--llvm-version'], capture=True) != 'LLVM ' + version:
        raise ToolError(f'Expected the ESP32-S31 wamrc with Espressif LLVM {version}: {compiler}')
    if command([compiler, '--pxa-llvm-revision'], capture=True) != pin['commit']:
        raise ToolError(f'Wrong Espressif LLVM revision for ESP32-S31: {compiler}')
    if command([compiler, '--pxa-sched-model'], capture=True) != pin['schedule_cpu']:
        raise ToolError(f'Missing ESP32-S31 scheduling model: {compiler}')
    return compiler.resolve()


def lock_project(project: Project, root: Path, wasi: Path, wamrc: Path, *, update=False):
    wamr = json.loads((root / 'config/wamr.json').read_text())
    current = {'schema': 'pxa-lock-1', 'sdk': sdk_identity(root),
               'toolchain': {'wasi_version': (wasi / 'VERSION').read_text().partition('\n')[0].strip(),
                             'clang_sha256': digest(executable(wasi / 'bin/clang')),
                             'wamrc_sha256': digest(wamrc), 'recipe': wamr},
               'core': project.metadata.get('min_core', project.metadata.get('min_sdk', [2, 0]))}
    path = project.path / 'pxa.lock'
    if path.exists() and not update:
        previous = json.loads(path.read_text())
        if current != previous:
            raise ToolError('Locked SDK/toolchain differs. Run pxa sdk update explicitly; existing projects never follow latest.')
    else:
        atomic_json(path, current)
    return current
