"""Board-local scaffolding and static preflight against the current board port."""
from __future__ import annotations

import json
from pathlib import Path
import re

from .common import ToolError, atomic_json, evidence, run


def setup(workspace, platform='all'):
    from . import VERSION
    from .integration import install
    root, _ = contract(workspace)
    path = root / '.pxa/agent.json'
    if path.exists() and json.loads(path.read_text()).get('mode') != 'board':
        raise ToolError('An app environment already exists here; use a separate firmware worktree')
    from .scope import finish
    finish(root)
    integration = install(root, platforms=platform, mode='board')
    atomic_json(path, {'schema': 'pxa-agent-workspace-1', 'mode': 'board', 'engine': 'native',
                      'kit_version': VERSION, 'sdk': str(root / 'deps/pxa-system')})
    return {'mode': 'board', 'integration': integration, 'idf_installed': False,
            'next': 'Use board init or scope begin --mode board --board NAME before editing'}


def build(workspace, name):
    from .scope import enforce
    root, _ = contract(workspace)
    result = inspect(root, name)
    if not result['static_ready']:
        raise ToolError('Board preflight failed: ' + json.dumps(result, ensure_ascii=False))
    output = evidence(root, 'pxa-board-build')
    try:
        log = run([root / 'tools/firmware.sh', name, 'build'], cwd=root, timeout=1800)
    except ToolError as error:
        (output / 'build.log').write_text(str(error))
        raise
    finally:
        enforce(root)
    (output / 'build.log').write_text(log)
    return {'built': True, 'board': name, 'log': str(output / 'build.log'), 'hardware_tested': False}


def board_id(value):
    if not isinstance(value, str) or not re.fullmatch(r'[a-z][a-z0-9-]{1,47}', value):
        raise ToolError('Board ID must be 2..48 lowercase letters, digits or hyphens')
    return value


def contract(workspace):
    root = Path(workspace).resolve()
    api = root / 'host/esp-idf/components/pxa_product/include/pxa/pxa_board_port.h'
    selection = root / 'firmware/components/pxa_board_common/include/pxa_board_common/selected.h'
    if not all(path.is_file() for path in (api, selection, root / 'tools/firmware.sh')):
        raise ToolError('Choose a PXA firmware workspace with the product and board selection headers')
    required_types = ('pxa_board_port_t', 'display_profile', 'initialize')
    text = api.read_text()
    if (any(symbol not in text for symbol in required_types) or
            'pxa_board_selected' not in selection.read_text()):
        raise ToolError('Unsupported board-port contract; inspect the current declaration in this checkout')
    return root, api


def initialize(workspace, name, *, target, reference=None):
    from .scope import begin
    root, api = contract(workspace)
    name = board_id(name)
    if target not in ('esp32s3', 'esp32s31', 'esp32p4'):
        raise ToolError('This scaffold supports esp32s3, esp32s31 and esp32p4; a new CPU backend is separate platform work')
    destination = root / 'firmware/boards' / name
    if destination.exists() or destination.is_symlink():
        raise ToolError('The board directory already exists; inspect it instead of replacing it')
    if reference and not (root / 'firmware/boards' / board_id(reference) / 'board.cmake').is_file():
        raise ToolError('Reference board is missing')
    scope = begin(root, mode='board', board=name)
    spec = {'schema': 'pxa-board-port-1', 'board': name, 'target': target, 'reference': reference,
            'schematic': None, 'flash_mb': None, 'psram_mb': None,
            'display': {'controller': None, 'bus': None, 'width': None, 'height': None,
                        'rotation': None, 'rgb565_byte_order': None},
            'pins': {}, 'input': [], 'power': None, 'storage': None}
    files = {
        'board.cmake': f'set(PXA_BOARD_TARGET "{target}")\nset(PXA_BOARD_COMPONENT "{name}")\n',
        'CMakeLists.txt': 'idf_component_register(SRCS "src/board.cc"\n    PRIV_REQUIRES lvgl pxa_product pxa_board_common)\n',
        'idf_component.yml': 'dependencies: {}\n# Add only this board\'s physical driver dependencies here.\n',
        'src/board.cc': '''#include <pxa/pxa_board_port.h>
#include <pxa_board_common/selected.h>

// Bring-up gate: no GPIO, power rail or flash layout is guessed.
#error PXA_BOARD_BRINGUP_REQUIRED: implement verified hardware before building

static bool initialize(void*) { return false; }
static lv_display_t* display(void*) { return nullptr; }
static void display_profile(void*, pxsys_display_profile_t*) {}

extern "C" const pxa_board_port_t* pxa_board_selected(void) {
    static const pxa_board_port_t port = {
        .struct_size = sizeof(pxa_board_port_t),
        .initialize = initialize,
        .display = display,
        .display_profile = display_profile,
    };
    return &port;
}
''',
        'board-port.json': json.dumps(spec, ensure_ascii=False, indent=2) + '\n',
        'sdkconfig.defaults': '# Set flash, PSRAM, storage label and mount point from verified hardware.\n',
        'partitions.csv': '# Define offsets and sizes after verifying actual flash capacity.\n',
        'AGENTS.md': f'''# {name} board port

Edit this board directory and simulator/profiles/{name}.toml only.
Keep generated idf-<major.minor>.lock files in this board directory. Do not edit PXA interfaces, SDK,
runtime, shared board components or another board.
Use the existing API at {api.relative_to(root)} read-only.
Read the installed pxa-board-port skill. Complete board-port.json from the
schematic/datasheets before implementing GPIO, power, display and storage.
Keep the compile-time bring-up gate until actual drivers and partitions exist.
Run board check and scope check before building and delivering.
'''
    }
    for relative, value in files.items():
        path = destination / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(value)
    return {'directory': str(destination), 'scope': scope, 'buildable': False,
            'next': 'Complete board-port.json, implement the existing callbacks, then board check. No firmware was flashed.'}


def inspect(workspace, name):
    from .scope import check
    root, api = contract(workspace)
    name = board_id(name)
    directory = root / 'firmware/boards' / name
    if directory.resolve() != directory or not directory.is_dir():
        raise ToolError('Choose an existing board directory without symlinks')
    required = ('board.cmake', 'CMakeLists.txt', 'idf_component.yml', 'sdkconfig.defaults', 'partitions.csv')
    missing = [p for p in required if not (directory / p).is_file()]
    selected = directory
    board_config = directory / 'board.cmake'
    if board_config.is_file():
        component = re.search(
            r'^\s*set\(\s*PXA_BOARD_COMPONENT\s+"?([a-z][a-z0-9-]{1,47})"?\s*\)',
            board_config.read_text(), re.MULTILINE,
        )
        if component:
            selected = directory.parent / component[1]
    gates = []
    has_selector = False
    for board_dir in sorted({directory, selected}):
        if board_dir.resolve() != board_dir:
            continue
        for path in (board_dir / 'src').rglob('*'):
            if (path.suffix not in ('.c', '.cc', '.cpp', '.cxx') or
                    path.is_symlink() or not path.is_file()):
                continue
            source = path.read_text(errors='replace')
            if 'PXA_BOARD_BRINGUP_REQUIRED' in source:
                gates.append(str(path))
            if (board_dir == selected and
                    re.search(r'\bpxa_board_selected\s*\(\s*(?:void)?\s*\)\s*\{', source)):
                has_selector = True
    if not has_selector:
        missing.append('pxa_board_selected() implementation')
    spec = directory / 'board-port.json'
    unknown = []
    if spec.exists():
        data = json.loads(spec.read_text())
        for key in ('schematic', 'flash_mb', 'psram_mb', 'pins', 'input', 'power', 'storage'):
            if data.get(key) is None or data.get(key) == {}:
                unknown.append(key)
        for key in ('controller', 'bus', 'width', 'height', 'rotation', 'rgb565_byte_order'):
            if data.get('display', {}).get(key) is None:
                unknown.append('display.' + key)
    partitions = directory / 'partitions.csv'
    if partitions.is_file() and not any(line.strip() and not line.lstrip().startswith('#')
                                        for line in partitions.read_text().splitlines()):
        missing.append('partition entries')
    scope = check(root)
    scope_matches = scope.get('mode') == 'board' and str(directory) in scope.get('allowed', [])
    return {'board': name, 'contract': str(api), 'missing': missing, 'unknown_hardware': unknown,
            'bringup_gates': gates, 'scope': scope,
            'scope_matches_board': scope_matches,
            'static_ready': not (missing or gates or unknown) and scope.get('passed', False) and scope_matches,
            'hardware_tested': False, 'build_command': ['tools/firmware.sh', name, 'build'],
            'acceptance': ['boot/reset', 'RGB565 colors/rotation', 'display completion FPS',
                           'touch/controller/release', 'app start/stop', 'memory', 'storage persistence'],
            'note': 'Static preflight is not a firmware build or physical device acceptance.'}
