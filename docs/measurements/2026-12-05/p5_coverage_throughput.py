#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Measure covergroup sampling throughput with collection off and on.

Each configuration (design, tier, mode) runs a short and a long stimulus
from the same saved SIR; the rate is the difference of the iterations over
the difference of the process CPU times, the median over the timed blocks
after one warm-up block. Each collected run's coverage file is checked
against counts computed independently from the same generator.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import statistics
import subprocess
import tempfile
import time

SIZES = (50_000, 500_000)


def lcg(n):
    word = 1
    for _ in range(n):
        word = (word * 1664525 + 1013904223) & 0xFFFFFFFF
        yield word


def expected(design, n):
    """Bin hits in file order, from the generator alone (19.5, 19.5.2, 19.6)."""
    keys, lanes = [], []
    for word in lcg(n):
        keys.append((word >> 16) & 3)
        lanes.append((word >> 22) & 1)
    buckets = [keys.count(v) for v in range(4)]
    flags = [lanes.count(v) for v in range(2)]
    pairs = [sum(1 for k, b in zip(keys, lanes) if (k, b) == (kv, bv))
             for kv in range(4) for bv in range(2)]
    if design == 'direct':
        return buckets + flags + pairs
    up = sum(1 for i in range(2, n) if keys[i - 2:i + 1] == [0, 1, 2])
    twice = sum(1 for i in range(1, n) if keys[i - 1] == keys[i] == 3)
    steps = [sum(1 for i in range(1, n) if (keys[i - 1], keys[i]) == (a, b))
             for a in range(4) for b in range(4)]
    return buckets + [up, twice] + steps + flags + pairs


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def run(args, cwd):
    start = time.perf_counter()
    proc = subprocess.Popen(args, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    _, status, usage = os.wait4(proc.pid, 0)
    wall = time.perf_counter() - start
    out = proc.stdout.read().decode()
    err = proc.stderr.read().decode()
    proc.stdout.close()
    proc.stderr.close()
    if os.waitstatus_to_exitcode(status) != 0:
        raise SystemExit(f'{args}: {err}')
    rss = usage.ru_maxrss if platform.system() == 'Darwin' else usage.ru_maxrss * 1024
    return out, wall, usage.ru_utime + usage.ru_stime, rss


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--blocks', type=int, default=5)
    parser.add_argument('-o', '--output', type=Path, required=True)
    parser.add_argument('designs', nargs='+', type=Path,
                        help='direct=<file.sv> or event=<file.sv>')
    opts = parser.parse_args()
    exe = opts.kirimasim.resolve()
    version = subprocess.run([exe, '--version'], capture_output=True, text=True).stdout.strip()
    rows, outputs, identity = [], {}, {}
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        saved = {}
        for spec in opts.designs:
            name, source = str(spec).split('=', 1)
            source = Path(source).resolve()
            sir = work / f'{name}.sir'
            sir.write_text(subprocess.run([exe, '--dump-sir=1', source], capture_output=True,
                                          text=True, check=True).stdout)
            saved[name] = sir
            identity[name] = {'source': source.name, 'source_sha256': digest(source),
                              'sir_sha256': digest(sir)}
        configs = [(d, tier, mode) for d in saved for tier in ('vm', 'native')
                   for mode in ('off', 'on')]
        for block in range(opts.blocks + 1):
            for design, tier, mode in configs:
                for n in SIZES:
                    args = [exe, '--tier=' + tier, '--cache-dir=' + str(work / 'cache'),
                            '--load-sir=' + str(saved[design]), f'+n={n}']
                    if mode == 'on':
                        args += ['+collect', '--coverage=' + str(work / 'c.json')]
                    load = os.getloadavg()[0]
                    out, wall, cpu, rss = run(args, work)
                    word = out.strip().splitlines()[-1]
                    outputs.setdefault((design, n), word)
                    assert outputs[(design, n)] == word, (design, tier, mode, n, word)
                    if mode == 'on' and block == 0:
                        hits = [p['hits'] for p in json.loads((work / 'c.json').read_text())['points']]
                        assert hits == expected(design, n), (design, tier, n)
                    rows.append([block, design, tier, mode, n, wall, cpu, rss, load])
    summary = {}
    for design, tier, mode in configs:
        key = f'{design}-{tier}-{mode}'
        timed = [r for r in rows if r[0] > 0 and r[1:4] == [design, tier, mode]]
        cpu, wall = [], []
        for block in range(1, opts.blocks + 1):
            short, long = (next(r for r in timed if r[0] == block and r[4] == n) for n in SIZES)
            cpu.append((SIZES[1] - SIZES[0]) / (long[6] - short[6]))
            wall.append((SIZES[1] - SIZES[0]) / (long[5] - short[5]))
        summary[key] = {'cpu_iterations_per_second': statistics.median(cpu),
                        'wall_iterations_per_second': statistics.median(wall),
                        'peak_rss_bytes_median': statistics.median(
                            r[7] for r in timed if r[4] == SIZES[1])}
    record = {
        'comparison': 'Same saved design and stimulus with collection off, or on with the '
                      'coverage file written; direct sample() calls and sampling on a clock edge',
        'version': version,
        'binary_sha256': digest(exe),
        'designs': identity,
        'platform': platform.platform(),
        'cores': os.cpu_count(),
        'sizes': list(SIZES),
        'timed_blocks': opts.blocks,
        'warmup_blocks': 1,
        'checked_bin_counts': {d: len(expected(d, SIZES[0])) for d in saved},
        'outputs': {f'{d}-{n}': w for (d, n), w in sorted(outputs.items())},
        'columns': ['block', 'design', 'tier', 'mode', 'n', 'wall', 'cpu', 'rss', 'load'],
        'rows': rows,
        'summary': summary,
    }
    opts.output.write_text(json.dumps(record, indent=1) + '\n')
    for key, value in summary.items():
        print(f"{key:22} {value['cpu_iterations_per_second'] / 1e6:6.2f} M/s cpu  "
              f"{value['peak_rss_bytes_median'] / 2**20:6.1f} MiB")


if __name__ == '__main__':
    main()
