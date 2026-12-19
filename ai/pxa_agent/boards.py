"""Board-local scaffolding and static preflight against the current board port."""
from __future__ import annotations

import json
from pathlib import Path
import re
from typing import Literal, get_args

from .common import ToolError, atomic_json, evidence, run


# The standalone agent kit has no firmware checkout. Keep the CLI, the MCP
# schema and scenario validation on the same set of published profiles.
FirmwareBoard = Literal[
    'pai-touch', 'doit-gamekit-2', 'esp32s31-korvo-1', 'esp-mosaico', 'sensecap-watcher',
    'doit-esp32s31-devkit', 'espp4-a', 'm5stack-tab5', 'lilygo-t-deck',
]
SimulatorProfile = Literal[FirmwareBoard, 'generic']
FIRMWARE_BOARDS = get_args(FirmwareBoard)
SIMULATOR_PROFILES = get_args(SimulatorProfile)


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


def build(workspace, name, *, profile='balanced'):
    from .scope import enforce
    root, _ = contract(workspace)
    result = inspect(root, name)
    if not result['static_ready']:
        raise ToolError('Board preflight failed: ' + json.dumps(result, ensure_ascii=False))
    output = evidence(root, 'pxa-board-build')
    try:
        log = run([root / 'tools/firmware.sh', name, 'build', '--profile', profile], cwd=root, timeout=1800)
    except ToolError as error:
        (output / 'build.log').write_text(str(error))
        raise
    finally:
        enforce(root)
    (output / 'build.log').write_text(log)
    return {'built': True, 'board': name, 'profile': profile, 'log': str(output / 'build.log'), 'hardware_tested': False}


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


def workspace_tool(root, action, name, *options):
    # The firmware checkout owns its templates, layout rules and hardware schema.
    tool = root / 'tools/board.sh'
    if not tool.is_file() or tool.resolve() != tool:
        raise ToolError('Use a firmware workspace with tools/board.sh for board generation and checks')
    output = run([tool, action, name, *options, '--json'], cwd=root, timeout=60)
    result = json.loads(output)
    if not isinstance(result, dict) or result.get('board') != name:
        raise ToolError('Unexpected workspace board tool response')
    return result


def initialize(workspace, name, *, target, reference=None, template='minimal', layout=None):
    from .scope import begin, enforce
    root, _ = contract(workspace)
    name = board_id(name)
    destination = root / 'firmware/boards' / name
    if destination.exists() or destination.is_symlink():
        raise ToolError('The board directory already exists; inspect it instead of replacing it')
    options = ['--target', target, '--template', template]
    if reference:
        options.extend(['--reference', board_id(reference)])
    if layout:
        options.extend(['--layout', layout])
    if not (root / 'tools/board.sh').is_file():
        raise ToolError('This firmware workspace is missing tools/board.sh')
    scope = begin(root, mode='board', board=name)
    try:
        result = workspace_tool(root, 'new', name, *options)
    finally:
        enforce(root)
    if destination.resolve() != destination or not destination.is_dir():
        raise ToolError('The workspace did not create the requested board directory')
    return {**result, 'directory': str(destination), 'scope': scope, 'buildable': False,
            'next': 'Complete board-port.json, hardware and storage, then run board check. No firmware was flashed.'}


def inspect(workspace, name):
    from .scope import check
    root, api = contract(workspace)
    name = board_id(name)
    directory = root / 'firmware/boards' / name
    if directory.resolve() != directory or not directory.is_dir():
        raise ToolError('Choose an existing board directory without symlinks')
    result = workspace_tool(root, 'inspect', name)
    scope = check(root)
    matches = scope.get('mode') == 'board' and str(directory) in scope.get('allowed', [])
    return {**result, 'contract': str(api), 'scope': scope, 'scope_matches_board': matches,
            'static_ready': result.get('static_ready') is True and scope.get('passed', False) and matches,
            'hardware_tested': False, 'build_command': ['tools/firmware.sh', name, 'build'],
            'acceptance': ['boot/reset', 'RGB565 colors/rotation', 'display completion FPS',
                           'touch/controller/release', 'app start/stop', 'memory', 'storage persistence'],
            'note': 'Static preflight is not a firmware build or physical device acceptance.'}
