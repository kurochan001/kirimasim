#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The flow of the P6 M8 acceptance (docs/notes/p6-acceptance-proposal.md
section 5): fetch the IHP sg13g2 standard cells at a pinned commit into a
work directory outside the repository, synthesize bench/acceptance/acc.v
with Yosys to a gate-level netlist of those cells, and run the netlist
beside its RTL (bench/acceptance/tb.v) on both tiers of kirimasim, with
the timing checks on and off, and on Icarus Verilog. It prints, as JSON,
the versions of the tools, the cells by type, the host and its load, and
for each run its cycles, mismatches against the RTL, checksum, and the
median time of --runs runs (PERFORMANCE.md 5.3: the runs take turns, in an
order that alternates, and a load above half the logical CPUs before or
after marks the times exploratory).

  tools/acceptance_flow.py --work ../acceptance-work \\
      --kirimasim build/release/src/driver/kirimasim \\
      --iverilog /opt/homebrew/Cellar/icarus-verilog/13.0/bin --runs 5

Each time is that of the whole command. The native tier runs once before
it is timed, so that its times leave out the C++ build, which the cache
keeps. The exit code is 1 when a run has a
mismatch or the runs' checksums differ.

Run by hand, not in CI: Yosys and Icarus are not on the runners. Nothing
it fetches or writes belongs in the repository (PERFORMANCE.md 5.2,
category C), so the work directory must be outside it."""

import argparse
import json
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import time
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BENCH = ROOT / 'bench' / 'acceptance'

# IHP-Open-PDK (Apache-2.0), at the commit of the cell library survey
# (docs/notes/p6-cell-library-survey.md).
PDK_URL = 'https://github.com/IHP-GmbH/IHP-Open-PDK'
PDK_COMMIT = 'e73adb4045731ddec21634146d536380057f6a26'
CELLS = 'ihp-sg13g2/libs.ref/sg13g2_stdcell'
LIBERTY = f'{CELLS}/lib/sg13g2_stdcell_typ_1p20V_25C.lib'
MODELS = [f'{CELLS}/verilog/sg13g2_stdcell.v', f'{CELLS}/verilog/sg13g2_udp.v']
PDK_FILES = ['/LICENSE*', f'/{CELLS}/verilog/*', f'/{LIBERTY}']

RESULT = re.compile(r'cycles=(\d+) mismatches=(\d+) checksum=([0-9a-fxz]+)')


def run(cmd, cwd, **kwargs):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, check=True, text=True,
                          capture_output=True, **kwargs)


def fetch_pdk(work):
    """The cells at PDK_COMMIT, by a sparse checkout without other blobs."""
    pdk = work / 'pdk'
    if (pdk / '.git').is_dir():
        if run(['git', 'rev-parse', 'HEAD'], pdk).stdout.strip() == PDK_COMMIT:
            return pdk
        shutil.rmtree(pdk)
    pdk.mkdir(parents=True)
    run(['git', 'init', '-q'], pdk)
    run(['git', 'remote', 'add', 'origin', PDK_URL], pdk)
    run(['git', 'sparse-checkout', 'set', '--no-cone', *PDK_FILES], pdk)
    run(['git', 'fetch', '-q', '--depth=1', '--filter=blob:none', 'origin', PDK_COMMIT], pdk)
    run(['git', 'checkout', '-q', 'FETCH_HEAD'], pdk)
    return pdk


def synthesize(yosys, pdk, work):
    """The netlist, its module renamed acc_net beside the RTL's acc, and
    its cells by type, the most used first."""
    liberty = pdk / LIBERTY
    script = (f'read_verilog {BENCH / "acc.v"}; synth -top acc -flatten; '
              f'dfflibmap -liberty {liberty}; abc -liberty {liberty}; opt_clean; '
              'hilomap -hicell sg13g2_tiehi L_HI -locell sg13g2_tielo L_LO; opt_clean; '
              'rename acc acc_net; write_verilog -noattr -noexpr -nohex -nodec net.v')
    run([yosys, '-q', '-p', script], work)
    netlist = work / 'net.v'
    cells = Counter(re.findall(r'^\s*(sg13g2_\w+)\s', netlist.read_text(), re.M))
    return netlist, dict(sorted(cells.items(), key=lambda c: (-c[1], c[0])))


def host():
    """The machine, by nothing that identifies it (PERFORMANCE.md 5.3)."""
    info = {'os': platform.platform(), 'logical_cpus': os.cpu_count()}
    if sys.platform == 'darwin':
        info['cpu'] = run(['sysctl', '-n', 'machdep.cpu.brand_string'], ROOT).stdout.strip()
        info['memory_gib'] = int(run(['sysctl', '-n', 'hw.memsize'], ROOT).stdout) // 2**30
    elif Path('/proc/cpuinfo').exists():
        names = re.findall(r'^model name\s*:\s*(.+)$', Path('/proc/cpuinfo').read_text(), re.M)
        info['cpu'] = names[0] if names else platform.processor()
        total = re.search(r'^MemTotal:\s*(\d+) kB', Path('/proc/meminfo').read_text(), re.M)
        info['memory_gib'] = int(total[1]) // 2**20 if total else None
    return info


def simulate(args, pdk, netlist, work):
    """Each command's result, the same in every run, and its median time."""
    sources = [BENCH / 'tb.v', BENCH / 'acc.v', netlist, *(pdk / m for m in MODELS)]
    define = f'-DCYCLES={args.cycles}'
    commands = {}
    for tier in args.tier:
        for checks in ('on', 'off'):
            # The netlist has no `timescale of its own: one compilation unit.
            cmd = [args.kirimasim, f'--tier={tier}', '--single-unit', f'--timing-checks={checks}',
                   f'--cache-dir={work / "cache"}', define, *sources]
            if tier == 'native':
                run(cmd, work)
            commands[f'kirimasim-{tier}-checks-{checks}'] = cmd
    if args.iverilog:
        iverilog = Path(args.iverilog)
        run([iverilog / 'iverilog', '-gspecify', define, '-o', work / 'tb.vvp', *sources], work)
        commands['icarus'] = [iverilog / 'vvp', '-n', work / 'tb.vvp']
    names = list(commands)
    seconds = {name: [] for name in names}
    results = {name: set() for name in names}
    for turn in range(args.runs):
        for name in names if turn % 2 == 0 else reversed(names):
            start = time.monotonic()
            ran = run(commands[name], work)
            seconds[name].append(time.monotonic() - start)
            found = RESULT.search(ran.stdout)
            if found is None:
                raise SystemExit(f'{name}: no result line\n{ran.stdout}\n{ran.stderr}')
            results[name].add(found.groups())
    runs = {}
    for name in names:
        if len(results[name]) != 1:
            raise SystemExit(f'{name}: the runs differ: {sorted(results[name])}')
        cycles, mismatches, checksum = results[name].pop()
        runs[name] = {'cycles': int(cycles), 'mismatches': int(mismatches), 'checksum': checksum,
                      'median_seconds': round(statistics.median(seconds[name]), 2),
                      'runs': args.runs}
    return runs


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--work', type=Path, required=True,
                        help='a directory outside the repository for the cells and the netlist')
    parser.add_argument('--kirimasim', type=Path,
                        default=ROOT / 'build' / 'release' / 'src' / 'driver' / 'kirimasim')
    parser.add_argument('--yosys', default='yosys')
    parser.add_argument('--iverilog', help='the directory of iverilog and vvp (none: no Icarus run)')
    parser.add_argument('--cycles', type=int, default=20000)
    parser.add_argument('--runs', type=int, default=1, help='runs of each, for the median time')
    parser.add_argument('--tier', action='append', choices=('vm', 'native'))
    args = parser.parse_args()
    args.tier = args.tier or ['vm', 'native']
    # The tools run in the work directory.
    args.kirimasim = args.kirimasim.resolve()
    if args.iverilog:
        args.iverilog = str(Path(args.iverilog).resolve())
    work = args.work.resolve()
    if work == ROOT or ROOT in work.parents:
        parser.error('the work directory must be outside the repository')
    work.mkdir(parents=True, exist_ok=True)
    pdk = fetch_pdk(work)
    netlist, cells = synthesize(args.yosys, pdk, work)
    before = os.getloadavg()[0]
    runs = simulate(args, pdk, netlist, work)
    after = os.getloadavg()[0]
    versions = {
        'kirimasim': run([args.kirimasim, '--version'], work).stdout.strip(),
        'yosys': run([args.yosys, '-V'], work).stdout.strip(),
        'pdk': f'IHP-Open-PDK {PDK_COMMIT}',
    }
    if args.iverilog:
        ran = subprocess.run([str(Path(args.iverilog) / 'iverilog'), '-V'], cwd=work, text=True,
                             capture_output=True, stdin=subprocess.DEVNULL)
        versions['icarus'] = (ran.stdout or ran.stderr).splitlines()[0]
    half = (os.cpu_count() or 1) / 2
    load = {'before': round(before, 2), 'after': round(after, 2),
            'exploratory': before > half or after > half}
    report = {'versions': versions, 'host': host(), 'load': load, 'cells': sum(cells.values()),
              'by_type': cells, 'runs': runs}
    print(json.dumps(report, indent=2))
    checksums = {r['checksum'] for r in runs.values()}
    return 0 if all(r['mismatches'] == 0 for r in runs.values()) and len(checksums) == 1 else 1


if __name__ == '__main__':
    sys.exit(main())
