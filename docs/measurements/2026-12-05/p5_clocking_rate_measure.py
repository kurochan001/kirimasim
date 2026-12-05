#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""P5.4 measurement: drives and samples per CPU second of a clocking block
of eight outputs and eight inputs, on both tiers
(docs/notes/p5-clocking-vif-proposal.md, "Measurements").

Usage: p5_clocking_rate_measure.py <native cache directory>, after building
the release preset; it writes p5-clocking-rate.json beside itself. Each
sample is the CPU time of the configured count less that of one cycle, so
compilation and start-up cancel; five samples per tier, alternating."""
import json, os, platform, resource, statistics, subprocess, sys, tempfile, time
from pathlib import Path
W = Path(__file__).resolve().parents[3]
K = W / 'build/release/src/driver/kirimasim'  # the binary measured
OUT = Path(__file__).resolve().parent
CACHE = Path(sys.argv[1])
SAMPLES, CYCLES = 5, 200000
OPERATIONS = 16  # eight samples and eight drives per cycle


def run(sir, tier, count):
    args = [str(K), f'--tier={tier}', f'--cache-dir={CACHE}', f'--load-sir={sir}', f'+n={count}']
    before = resource.getrusage(resource.RUSAGE_CHILDREN)
    t0 = time.monotonic()
    r = subprocess.run(args, capture_output=True, text=True, timeout=900)
    wall = time.monotonic() - t0
    after = resource.getrusage(resource.RUSAGE_CHILDREN)
    assert r.returncode == 0, r.stderr[-400:]
    cpu = (after.ru_utime - before.ru_utime) + (after.ru_stime - before.ru_stime)
    lines = [line for line in r.stdout.splitlines() if line.startswith('acc=')]
    return dict(cpu=cpu, wall=wall, output=lines, load=os.getloadavg()[0])


def main():
    version = subprocess.run([str(K), '--version'], capture_output=True, text=True).stdout.strip()
    # --version names the commit of the last configure; the tree measured is HEAD.
    revision = subprocess.run(['git', '-C', str(W), 'rev-parse', 'HEAD'], capture_output=True,
                              text=True, check=True).stdout.strip()
    with tempfile.TemporaryDirectory(prefix='p5-clocking-rate-') as tmp:
        sir = Path(tmp) / 'rate.sir'
        dump = subprocess.run([str(K), '--dump-sir=1', str(OUT / 'p5_clocking_rate.sv')],
                              capture_output=True, check=True)
        sir.write_bytes(dump.stdout)
        tiers = {'vm': [], 'native': []}
        outputs = {}
        for _ in range(SAMPLES):
            for tier in tiers:
                full, one = run(sir, tier, CYCLES), run(sir, tier, 1)
                tiers[tier].append(full['cpu'] - one['cpu'])
                outputs.setdefault(tier, full['output'])
    assert outputs['vm'] == outputs['native'], outputs
    result = {
        'purpose': 'P5.4: drives and samples per CPU second of a clocking block of eight '
                   'outputs and eight inputs (p5_clocking_rate.sv), on both tiers',
        'version': version, 'revision': revision, 'machine': platform.machine(),
        'system': platform.system(),
        'cycles': CYCLES, 'operations_per_cycle': OPERATIONS, 'samples': SAMPLES,
        'output': outputs['vm'],
        'tiers': {tier: {'cpu_seconds': values, 'median_cpu_seconds': statistics.median(values),
                         'operations_per_cpu_second':
                             round(CYCLES * OPERATIONS / statistics.median(values))}
                  for tier, values in tiers.items()},
    }
    (OUT / 'p5-clocking-rate.json').write_text(json.dumps(result, indent=1) + '\n')
    print(json.dumps(result['tiers'], indent=1))


if __name__ == '__main__':
    main()
