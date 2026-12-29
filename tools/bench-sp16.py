#!/usr/bin/env python3
"""Compare two ARM CLAPs under QEMU 7.2, with the matching qemu-plugin.h in build/."""
import argparse
import csv
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


def workloads():
    names = 'FM BD SD CP HH CY/CB EFM GND KIT TERRAIN PHASE VOX MODAL PLUCK GENDY PULSAR ORGAN KICK'.split()
    names += ['idle', 'FM keys triad', 'FM held', 'FM editor', 'FM replace', 'FM double', 'FM offset',
              'volume', 'cutoff', 'sparse volume', 'FM passage', 'FM replace editor', None, 'same volume',
              'MIDI clock', 'idle clock', 'PLUCK replace', 'MODAL replace', 'GENDY replace', 'filter bypass']
    cases = {i: name for i, name in enumerate(names) if name}
    cases.update({n + i: f'{names[i]} {engine}' for n, engine in ((100, 'MD'), (200, 'AR')) for i in (1, 2, 3, 4, 5, 6, 8)})
    cases.update({n + i: f'{names[i]} {engine}' for n, engine in ((200, 'V2'), (300, 'V1')) for i in (7, *range(9, 18))})
    cases.update({46: 'ORGAN replace', 47: 'ORGAN double', 48: 'ORGAN offset', 49: 'ORGAN clock each frame'})
    for i, spacing in enumerate((1, 2, 3, 4, 7, 15)):
        for start, sound in [(40, 'ORGAN'), (70, 'FM')]:
            cases[start+i] = f'{sound} same {spacing}f'
            cases[start+10+i] = f'{sound} moving {spacing}f'
    return cases


def build(directory, retrigger=False, sweep=False):
    runner = directory / 'run'
    plugin = directory / 'cache.so'
    subprocess.run(['arm-linux-gnueabi-g++', '-std=c++17', '-O2', '-march=armv7-a', '-marm', '-no-pie',
                    '-Wall', '-Wextra', '-Werror', '-Isrc', '-Ithird_party/sp16plugins', '-Ithird_party/clap/include',
                    *(['-DBENCH_RETRIGGER'] if retrigger else []),
                    *(['-DBENCH_SWEEP'] if sweep else []),
                    'tests/bench-sp16.cpp', '-static-libgcc', '-static-libstdc++', '-ldl', '-o', runner], check=True)
    subprocess.run(['cc', '-O3', '-fPIC', '-shared', '-I' + os.getenv('QEMU_PLUGIN_INCLUDE', 'build'),
                    'tools/qemu-callback-cache.c', '-o', plugin], check=True)
    symbols = subprocess.check_output(['arm-linux-gnueabi-nm', runner], text=True)
    markers = {key: addr for addr, key in re.findall(r'^(\w+) T bench_(begin|end)$', symbols, re.M)}
    return [shutil.which('qemu-arm'), '-cpu', 'cortex-a9', '-L', '/opt/sp16/sysroot',
            '-plugin', f"{plugin},begin={markers['begin']},end={markers['end']}", runner, directory / 'Machine.clap']


def measure(command, mode, padding):
    run = subprocess.run(command + [str(mode)], env={'CACHE_LAYOUT': padding},
                         capture_output=True, text=True, check=True)
    rows = [tuple(map(int, row.split())) for row in run.stderr.splitlines()]
    if ([r[0] for r in rows] != list(range(48, 193)) or any(len(r) != 5 or r[1] <= 0 for r in rows)
            or not rows[80][4] or not re.fullmatch(rf'result mode={mode} hash=[0-9a-f]{{16}} peak=[\d.]+ redraws=\d+\n', run.stdout)):
        raise ValueError(f'Incomplete measurement for case {mode}: {run.stdout}')
    return run.stdout, rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    pattern = parser.add_mutually_exclusive_group()
    pattern.add_argument('--sweep', action='store_true', help='Apply FM automation in every measured block (80-89)')
    pattern.add_argument('--retrigger', action='store_true', help='Measure drum and KIT attacks separately')
    parser.add_argument('--strict-cache', action='store_true',
                        help='Fail if any matched callback has more L1D or L1I misses')
    parser.add_argument('reference', type=Path)
    parser.add_argument('candidate', type=Path)
    cases = workloads()
    parser.add_argument('modes', nargs='*', type=int, help='Optional numeric workload subset')
    args = parser.parse_args()
    if args.retrigger:
        cases = {i: cases[i] + ' retrigger' for i in (1, 2, 3, 4, 5, 6, 7, 8, 17, *range(101, 107), 108, *range(201, 207), 208)}
    elif args.sweep:
        cases = {i: cases[i] + ' sweep' for i in range(80, 86)}
        cases.update({86: 'FM cutoff 1f', 87: 'FM alternating cutoff and volume',
                      88: 'FM cutoff frames 33-63', 89: 'FM cutoff 3f'})
    modes = args.modes or sorted(cases)
    if not set(modes) <= cases.keys():
        parser.error('Unknown workload. Valid modes are ' + ', '.join(map(str, sorted(cases))))
    writer = csv.writer(sys.stdout, lineterminator='\n')
    writer.writerow(['mode', 'case', 'layout', 'build', 'block', 'instructions', 'l1d', 'l1i', 'lines_at_128', 'audio_hash'])
    reference = {}
    counts = {}
    totals = {}
    slower = 0
    cache_rows = {}
    more_data = more_code = 0
    with tempfile.TemporaryDirectory(dir='build') as tmp:
        command = build(Path(tmp), args.retrigger, args.sweep)
        for name, path in [('reference', args.reference), ('candidate', args.candidate)]:
            # Always the same guest path and arguments, even for long input filenames.
            shutil.copyfile(path, command[-1])
            totals[name] = [0, 0, 0]
            print(name, hashlib.sha256(command[-1].read_bytes()).hexdigest(), file=sys.stderr)
            for mode in modes:
                for layout, padding in [('a', 'machine'), ('b', 'machine' + 'x' * 80)]:
                    result, rows = measure(command, mode, padding)
                    if result != reference.setdefault(mode, result):
                        raise ValueError(f'Audio, peak or redraw mismatch: {name} {mode} {layout}')
                    totals[name] = [value + sum(r[i] for r in rows) for i, value in enumerate(totals[name], 1)]
                    instructions = [r[1] for r in rows]
                    if layout == 'a':
                        counts[name, mode] = instructions
                    elif counts[name, mode] != instructions:
                        raise ValueError(f'Instruction counts changed with stack layout in case {mode}')
                    if name == 'candidate':
                        slower += sum(b > a for a, b in zip(counts['reference', mode], instructions))
                    if args.strict_cache:
                        if name == 'reference':
                            cache_rows[mode, layout] = rows
                        else:
                            # measure() checks block numbers and order. Compare each cache
                            # separately so a gain in one cannot hide a loss in the other.
                            for before, after in zip(cache_rows[mode, layout], rows):
                                more_data += after[2] > before[2]
                                more_code += after[3] > before[3]
                    digest = result.split()[2].split('=')[1]
                    writer.writerows([mode, cases[mode], layout, name, *row, digest] for row in rows)
            sys.stdout.flush()
    print(f'{len(modes)} cases, 2 layouts, {slower} callbacks with more instructions', file=sys.stderr)
    for label, before, after in zip(('instructions', 'L1D misses', 'L1I misses'), totals['reference'], totals['candidate']):
        print(f'{label}: {before} -> {after} ({(after / before - 1):+.2%})', file=sys.stderr)
    if args.strict_cache:
        print(f'Callbacks with more misses: L1D {more_data}, L1I {more_code}', file=sys.stderr)
    if slower or more_data or more_code:
        sys.exit('Check callback regressions in the CSV.')


if __name__ == '__main__':
    main()
