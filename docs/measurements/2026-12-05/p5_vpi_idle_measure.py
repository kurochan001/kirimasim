#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""P5.6 measurement: the fixed 25 with a VPI library loaded but idle against
the same build without one, on both tiers (docs/notes/p5-plan.md, P5.6
"Done when"; PERFORMANCE 2, the 10% triage rule).

Usage: p5_vpi_idle_measure.py <kirimasim-tests checkout> <native cache
directory>, after building the release preset; it writes
p5-vpi-idle.json beside itself."""
import hashlib, itertools, json, os, platform, resource, statistics, subprocess, sys, tempfile, time
from pathlib import Path
W = Path(__file__).resolve().parents[3]
K = W / 'build/release/src/driver/kirimasim'  # the binary measured
OUT = Path(__file__).resolve().parent
TESTS = Path(sys.argv[1])
CACHE = Path(sys.argv[2])
SAMPLES, LIMIT = 5, 1.10
# The fixed 25 and their counts, as in docs/measurements/2026-12-04/p5-rtl-fixed25.json.
CASES = json.loads((W / 'docs/measurements/2026-12-04/p5-rtl-fixed25.json').read_text())['cases']
COUNTS = {name: case['count'] for name, case in CASES.items()}


def source(name):
    own = W / 'bench' / (name + '.sv')
    return own if own.is_file() else TESTS / 'bench' / (name + '.sv')


def build_library(directory):
    library = directory / 'idle.vpi'
    shape = ['-bundle', '-undefined', 'dynamic_lookup'] if sys.platform == 'darwin' else ['-shared']
    subprocess.run(['cc', '-std=c11', '-O2', '-fPIC', '-I', str(W / 'src/kernel/include'),
                    str(OUT / 'p5_vpi_idle.c'), *shape, '-o', str(library)], check=True)
    return library


def run(sir, tier, vpi, count):
    args = [str(K), f'--tier={tier}', f'--cache-dir={CACHE}', f'--load-sir={sir}', f'+n={count}']
    args += [f'--vpi={vpi}'] if vpi else []
    before = resource.getrusage(resource.RUSAGE_CHILDREN)
    t0 = time.monotonic()
    r = subprocess.run(args, capture_output=True, text=True, timeout=900)
    wall = time.monotonic() - t0
    after = resource.getrusage(resource.RUSAGE_CHILDREN)
    assert r.returncode == 0, r.stderr[-400:]
    cpu = (after.ru_utime - before.ru_utime) + (after.ru_stime - before.ru_stime)
    return dict(cpu=cpu, wall=wall, output=r.stdout, load=os.getloadavg()[0])


def main():
    rows = []
    with tempfile.TemporaryDirectory(prefix='p5-vpi-idle-') as tmp:
        root = Path(tmp)
        library = build_library(root)
        sirs = {}
        for name in COUNTS:
            for arm in ('off', 'on'):
                sir = root / f'{name}-{arm}.sir'
                args = [str(K), '--dump-sir=1', str(source(name))]
                args += [f'--vpi={library}'] if arm == 'on' else []
                sir.write_text(subprocess.run(args, capture_output=True, text=True, check=True,
                                              timeout=300).stdout)
                sirs[name, arm] = sir
        for name, tier, arm in itertools.product(COUNTS, ('vm', 'native'), ('off', 'on')):
            run(sirs[name, arm], tier, library if arm == 'on' else None, 1)  # warm the cache
        for k, name, tier in itertools.product(range(SAMPLES), COUNTS, ('vm', 'native')):
            arms = ('off', 'on') if k % 2 == 0 else ('on', 'off')  # alternate the order
            for arm, count in itertools.product(arms, (1, COUNTS[name])):
                row = run(sirs[name, arm], tier, library if arm == 'on' else None, count)
                rows.append(dict(sample=k, case=name, tier=tier, arm=arm, count=count, **row))
    summary, outputs_agree = {}, True
    for name, tier in itertools.product(COUNTS, ('vm', 'native')):
        def delta(arm):
            return [next(r['cpu'] for r in rows if r['sample'] == k and r['case'] == name and r['tier'] == tier
                         and r['arm'] == arm and r['count'] == COUNTS[name])
                    - next(r['cpu'] for r in rows if r['sample'] == k and r['case'] == name and r['tier'] == tier
                           and r['arm'] == arm and r['count'] == 1)
                    for k in range(SAMPLES)]
        full = {r['output'] for r in rows if r['case'] == name and r['tier'] == tier and r['count'] == COUNTS[name]}
        outputs_agree &= len(full) == 1
        off, on = statistics.median(delta('off')), statistics.median(delta('on'))
        summary.setdefault(name, {})[tier] = dict(off_seconds=off, on_seconds=on, ratio=on / off)
    ratios = {tier: [summary[n][tier]['ratio'] for n in COUNTS] for tier in ('vm', 'native')}
    aggregate = {tier: dict(geometric_mean=statistics.geometric_mean(values), max=max(values),
                            over_limit=sorted(n for n in COUNTS if summary[n][tier]['ratio'] > LIMIT))
                 for tier, values in ratios.items()}
    for row in rows:
        row['output_sha256'] = hashlib.sha256(row.pop('output').encode()).hexdigest()
    doc = {
        'purpose': 'P5.6 "Done when": the fixed 25 with a VPI library loaded but idle (p5_vpi_idle.c) against the same build without one; a reproducible slowdown over 10% is triaged (PERFORMANCE 2).',
        'method': f'Format-1 SIR dumped per arm (with --vpi for the idle arm, which keeps the reflection rows), run with --load-sir on the VM and native tiers, warm native cache. {SAMPLES} samples per case and tier, the order of the arms alternating; each sample runs +n=1 and the configured count. CPU is user plus system time of the run. The ratio is the median of the differences (configured count minus n=1) with the library over the same without it.',
        'host_conditions': 'The one-minute load average is recorded per row.',
        'binary': hashlib.sha256(K.read_bytes()).hexdigest(),
        'version': subprocess.run([str(K), '--version'], capture_output=True, text=True).stdout.strip(),
        'platform': platform.platform(),
        'cpu': subprocess.run(['sysctl', '-n', 'machdep.cpu.brand_string'], capture_output=True, text=True).stdout.strip()
        if sys.platform == 'darwin' else platform.processor(),
        'logical_cpus': os.cpu_count(),
        'input_suite': subprocess.run(['git', '-C', str(TESTS), 'rev-parse', 'HEAD'], capture_output=True,
                                      text=True).stdout.strip(),
        'outputs_agree': outputs_agree,
        'aggregate': aggregate,
        'cases': summary,
        'rows': rows,
    }
    (OUT / 'p5-vpi-idle.json').write_text(json.dumps(doc, indent=1) + '\n')
    print(json.dumps(aggregate, indent=1), 'outputs agree' if outputs_agree else 'OUTPUTS DIFFER')


if __name__ == '__main__':
    main()
