#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""P5.4 measurements: attempts per CPU second of three properties on both
tiers, and the peak of distinct residuals per cell of the operator matrix.

Usage: p5_sva_measure.py <native cache directory>, after building the
release preset; it writes p5-sva-throughput.json beside itself."""
import hashlib, itertools, json, os, platform, resource, statistics, subprocess, sys, time
from pathlib import Path
W = Path(__file__).resolve().parents[3]
K = W / 'build/release/src/driver/kirimasim'  # the binary measured
OUT = W / 'docs/measurements/2026-12-05'
SV = OUT / 'p5_sva_throughput.sv'
CACHE = Path(sys.argv[1])
SMALL, LARGE, SAMPLES = 10000, 210000, 5
MODES = ['NONE', 'BOOLEAN', 'RANGE', 'OPEN']

def run(tier, mode, cycles):
    args = [str(K), f'--tier={tier}', '--stats=json', f'--cache-dir={CACHE}']
    args += [f'-D{mode}'] if mode != 'NONE' else []
    args += [str(SV), f'+cycles={cycles}']
    before = resource.getrusage(resource.RUSAGE_CHILDREN)
    t0 = time.monotonic()
    r = subprocess.run(args, capture_output=True, text=True, timeout=900)
    wall = time.monotonic() - t0
    after = resource.getrusage(resource.RUSAGE_CHILDREN)
    assert r.returncode == 0, r.stderr[-400:]
    lines = r.stdout.splitlines()
    stats = json.loads(lines[-1])
    cpu = (after.ru_utime - before.ru_utime) + (after.ru_stime - before.ru_stime)
    return dict(tier=tier, mode=mode, cycles=cycles, cpu=cpu, wall=wall, output=lines[0],
                attempts=stats.get('assertion.attempts', 0),
                residuals_peak=stats.get('assertion.residuals_peak', 0),
                load=os.getloadavg()[0])

rows = []
for tier in ('vm', 'native'):
    for mode in MODES:
        run(tier, mode, SMALL)  # warm the native cache
for k in range(SAMPLES):
    for tier, mode, cycles in itertools.product(('vm', 'native'), MODES, (SMALL, LARGE)):
        rows.append(dict(sample=k, **run(tier, mode, cycles)))
summary = {}
for tier in ('vm', 'native'):
    def per(mode, key):
        return [next(r[key] for r in rows if r['sample'] == k and r['tier'] == tier and r['mode'] == mode and r['cycles'] == LARGE)
                - next(r[key] for r in rows if r['sample'] == k and r['tier'] == tier and r['mode'] == mode and r['cycles'] == SMALL)
                for k in range(SAMPLES)]
    off = per('NONE', 'cpu')
    summary[tier] = {'cycles_per_cpu_second_without_assertions': (LARGE - SMALL) / statistics.median(off)}
    for mode in MODES[1:]:
        on = per(mode, 'cpu')
        attempts = per(mode, 'attempts')[0]
        extra = [a - b for a, b in zip(on, off)]
        summary[tier][mode.lower()] = {
            'cycles_per_cpu_second': (LARGE - SMALL) / statistics.median(on),
            'attempts_per_cpu_second_of_assertion_work': attempts / statistics.median(extra),
            'residuals_peak': max(r['residuals_peak'] for r in rows if r['tier'] == tier and r['mode'] == mode)}

# Distinct residuals per cell of the matrix (VM, from source).
counts = json.loads((W / 'tests/cli/sva_operator_counts.json').read_text())
peaks = {}
for name in sorted(counts):
    r = subprocess.run([str(K), '--stats=json', str(W / 'tests/suite/proc' / (name + '.sv'))],
                       capture_output=True, text=True, timeout=120)
    peaks[name] = json.loads(r.stdout.splitlines()[-1])['assertion.residuals_peak']
values = sorted(peaks.values())
doc = {
    'purpose': 'P5.4 measurements (docs/notes/p5-sva-proposal.md, "Measurements"): attempts per CPU second of three properties, and the peak of distinct residuals per property in the operator matrix.',
    'method': f'p5_sva_throughput.sv with -DBOOLEAN, -DRANGE, -DOPEN or none; {SAMPLES} interleaved samples of {SMALL} and {LARGE} clock events per tier, warm native cache. CPU is user plus system time of the run and its children. A rate takes the medians of the differences between the long and the short run; the assertion work is that difference with the property minus it without.',
    'host_conditions': 'Other build and test work ran at the same time; the one-minute load average is recorded per row.',
    'binary': hashlib.sha256(K.read_bytes()).hexdigest(),
    'version': subprocess.run([str(K), '--version'], capture_output=True, text=True).stdout.strip(),
    'platform': platform.platform(),
    'cpu': subprocess.run(['sysctl', '-n', 'machdep.cpu.brand_string'], capture_output=True, text=True).stdout.strip(),
    'summary': summary,
    'matrix_residuals_peak': {'cells': len(values), 'max': values[-1], 'median': statistics.median(values),
                              'histogram': {str(v): values.count(v) for v in sorted(set(values))},
                              'cells_above_8': {n: v for n, v in peaks.items() if v > 8}},
    'rows': rows,
}
(OUT / 'p5-sva-throughput.json').write_text(json.dumps(doc, indent=1) + '\n')
print(json.dumps(summary, indent=1))
print(doc['matrix_residuals_peak']['max'], doc['matrix_residuals_peak']['median'])
