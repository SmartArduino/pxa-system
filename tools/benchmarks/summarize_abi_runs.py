"""Summarize control runs, with optional voxel and input captures from the same build."""

import argparse
import json
from pathlib import Path
import re
import statistics


def read_serial(path):
    stages, logs, seen = [], [], set()
    current = None
    for line in path.read_text().splitlines():
        item = json.loads(line)
        kind, payload = item.get('kind'), item.get('payload')
        if not isinstance(payload, str):
            continue
        if kind == 'COMMAND' and payload.startswith('PACKAGE run '):
            current = {}
            stages.append(current)
        elif kind == 'COMMAND' and payload.startswith('PACKAGE stop '):
            current = None
        elif kind in ('LOG', 'RAW') and payload not in seen:
            seen.add(payload)
            if any(tag in payload for tag in ('AOT mapped:', 'WAMR dynamic:', 'Activation memory:', 'Component memory:')):
                logs.append(payload)
            if current is None:
                continue
            for label in ('VOXEL-STAGES', 'VOXEL-PIPE'):
                if label in payload:
                    pairs = re.findall(r'(\w+)=([0-9]+)', payload.split(label, 1)[1])
                    values = {key: int(value) for key, value in pairs}
                    if label != 'VOXEL-STAGES' or values.get('samples'):
                        current[label] = values
    return stages, logs


def add_voxel(row, path):
    data = json.loads(path.read_text())
    runs = data['runs']
    row.update(voxel_passed=data['passed'], voxel={})
    metrics = {
        'display_fps': [run['display_fps'] for run in runs],
        'raster_us': [run['raster']['mean_us'] for run in runs],
        'display_interval_us': [run['present']['mean_us'] for run in runs],
    }
    for name, values in metrics.items():
        row['voxel'][name] = {'runs': values, 'median': statistics.median(values)}
    row['memory'] = {phase: [run[phase + '_heap'] for run in runs] for phase in ('launch', 'steady')}
    row['stable_heap'] = [
        {k: v for k, v in run['memory_warm']['heap'].items() if k.endswith(('_total', '_free'))}
        for run in runs
    ]
    row['surface'] = runs[0]['memory_capture']['surface']
    serial = path.with_name('serial.jsonl')
    if serial.is_file():
        row['guest_stages'], row['allocator_logs'] = read_serial(serial)


def add_input(row, path):
    data = json.loads(path.read_text())
    row.update(input_passed=data['passed'], input={})
    for stage in ('guest', 'present', 'visible'):
        samples = [run['metrics'] for run in data['runs'] if run['metrics'][stage + '_count']]
        count = sum(m[stage + '_count'] for m in samples)
        if not count:
            row['input'][stage] = {'count': 0}
            continue
        row['input'][stage] = {
            'count': count,
            'weighted_mean_us': sum(m[stage + '_total_us'] for m in samples) / count,
            'run_mean_us': [m[stage + '_total_us'] / m[stage + '_count'] for m in samples],
            'run_p95_histogram_upper_us': [m[stage + '_p95_us'] for m in samples],
            'max_us': max(m[stage + '_max_us'] for m in samples),
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runs', type=Path, required=True,
                        help='Directory containing device-control-<variant>-final/report.json')
    root = parser.parse_args().runs.resolve()
    summary = {}
    for path in sorted(root.glob('device-control-*-final/report.json')):
        name = path.parent.name.removeprefix('device-control-').removesuffix('-final')
        data = json.loads(path.read_text())
        row = {'control_passed': data['passed'], 'control': {}}
        for phase in ('launch', 'steady'):
            values = [run[phase]['ns_per_call_median'] for run in data['runs']]
            row['control'][phase] = {'run_medians_ns': values, 'median_ns': statistics.median(values)}
        for kind, collect in (('voxel', add_voxel), ('input', add_input)):
            other = root / f'device-{kind}-{name}-final/report.json'
            if other.is_file():
                collect(row, other)
        summary[name] = row
    if not summary:
        parser.error('No control reports found')
    output = root / 'final-summary.json'
    output.write_text(json.dumps(summary, indent=2) + '\n')
    print(output)


if __name__ == '__main__':
    main()
