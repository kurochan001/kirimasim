#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The flow of the P6 M8 acceptance (docs/notes/p6-acceptance-proposal.md
sections 5 to 8): fetch the IHP sg13g2 standard cells at a pinned commit
into a work directory outside the repository, synthesize
bench/acceptance/acc.v with Yosys to a gate-level netlist of those cells,
write its SDF file with OpenSTA, and run the netlist beside its RTL
(bench/acceptance/tb.v) on both tiers of kirimasim, without and with the
SDF file and with the timing checks on and off, and on Icarus Verilog
without and with the SDF file. Then the violation on purpose: one data
input of one flip-flop changes inside its setup window once, on both
tiers. It prints, as JSON, the versions of the tools, the cells by type,
the SDF file's items, the host and its load, and for each run its cycles,
mismatches against the RTL, checksum, and the median time of --runs runs
(PERFORMANCE.md 5.3: the runs take turns, in an order that alternates, and
a load above half the logical CPUs before or after marks the times
exploratory), and the violation.

  tools/acceptance_flow.py --work ../acceptance-work \\
      --kirimasim build/release/src/driver/kirimasim \\
      --iverilog /opt/homebrew/Cellar/icarus-verilog/13.0/bin \\
      --sta ../opensta/build/sta --runs 5

Each time is that of the whole command. The native tier runs once before
it is timed, so that its times leave out the C++ build, which the cache
keeps. Without --sta, there is no SDF file, and only the runs without it.

The SDF file. OpenSTA writes the delays of each cell from the Liberty
file, with no parasitics, so each INTERCONNECT is 0. It writes HOLD and
REMOVAL with negative values, which IEEE 1497 does not allow there; it
allows them in SETUPHOLD and RECREM. The flow joins each SETUP and HOLD
on the same ports, and each RECOVERY and REMOVAL, into one SETUPHOLD or
RECREM with both limits, and changes nothing else. The runs with it use
--negative-timing-checks=on, so that the negative limits are used.

The exit code is 1 when a run has a mismatch, the runs' checksums differ,
or the violation on purpose is not one $setuphold violation at its
flip-flop and time, followed by mismatches from the next comparison.

Run by hand, not in CI: Yosys, OpenSTA and Icarus are not on the runners.
Nothing it fetches or writes belongs in the repository (PERFORMANCE.md
5.2, category C), so the work directory must be outside it."""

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

# The clock of tb.v: a period of 10 ns, rising at 10k + 5 ns.
PERIOD = 10
RESULT = re.compile(r'cycles=(\d+) mismatches=(\d+) first=(-?\d+) checksum=([0-9a-fxzXZ]+)')
VIOLATION = re.compile(r'warning: timing violation in (\S+): (\$\w+) (\w+), reference (.+?) at '
                       r'(\d+) (\w+), data (.+?) at (\d+) (\w+), limit (\d+) (\w+)')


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


# Each check that takes one limit, the check that takes both, and its side.
JOIN = {'SETUP': ('SETUPHOLD', 0), 'HOLD': ('SETUPHOLD', 1),
        'RECOVERY': ('RECREM', 0), 'REMOVAL': ('RECREM', 1)}
CHECK = re.compile(r'^(\s*)\((SETUP|HOLD|RECOVERY|REMOVAL) (\(\S+ \S+\)|\S+) (\(\S+ \S+\)|\S+) '
                   r'(\([^()]*\))\)$')


def triple(value):
    return [float(v) if v else None for v in value.strip('()').split(':')]


def conform(text):
    """The SDF file with each pair of checks on the same ports of one
    TIMINGCHECK joined, where the first of them was (IEEE 1497: the data
    or control port first, then the clock; the setup or recovery limit
    first; their sum above 0). A negative limit with no partner fails."""
    out, joined, block = [], Counter(), None
    for line in text.split('\n'):
        if line.strip() == '(TIMINGCHECK':
            out.append(line)
            block = []
            continue
        if block is None:
            out.append(line)
            continue
        if line.strip() != ')':
            block.append(line)
            continue
        pairs, order = {}, []
        for item in block:
            m = CHECK.match(item)
            if not m:
                order.append(item)
                continue
            kind, side = JOIN[m[2]]
            key = (kind, m[3], m[4])
            if key not in pairs:
                pairs[key] = [m[1], m[2], [None, None]]
                order.append(key)
            if pairs[key][2][side] is not None:
                raise SystemExit(f'two {m[2]} items on {m[3]} {m[4]}')
            pairs[key][2][side] = m[5]
        for entry in order:
            if isinstance(entry, str):
                out.append(entry)
                continue
            indent, name, (first, second) = pairs[entry]
            kind, data, reference = entry
            if first is None or second is None:
                alone = first or second
                if any(v is not None and v < 0 for v in triple(alone)):
                    raise SystemExit(f'a negative {name} limit on {data} {reference} alone')
                out.append(f'{indent}({name} {data} {reference} {alone})')
                continue
            if any(a + b <= 0 for a, b in zip(triple(first), triple(second))
                   if a is not None and b is not None):
                raise SystemExit(f'{kind} {data} {reference}: limits whose sum is not above 0')
            out.append(f'{indent}({kind} {data} {reference} {first} {second})')
            joined[kind] += 1
        out.append(line)
        block = None
    return '\n'.join(out), dict(sorted(joined.items()))


def write_sdf(sta, pdk, netlist, work):
    """acc.sdf from OpenSTA, its items by kind, and the pairs joined."""
    (work / 'sdf.tcl').write_text(
        f'read_liberty {pdk / LIBERTY}\nread_verilog {netlist}\nlink_design acc_net\n'
        f'create_clock -name clk -period {PERIOD} [get_ports clk]\n'
        'write_sdf -divider . -include_typ -no_timestamp -no_version sta.sdf\n')
    run([sta, '-no_init', '-no_splash', '-exit', work / 'sdf.tcl'], work)
    text, joined = conform((work / 'sta.sdf').read_text())
    (work / 'acc.sdf').write_text(text)
    items = Counter(re.findall(r'^\s*\((INTERCONNECT|IOPATH|SETUPHOLD|RECREM|SETUP|HOLD|RECOVERY|'
                               r'REMOVAL|WIDTH|PERIOD)\s', text, re.M))
    return dict(sorted(items.items())), joined


def violation_plan(netlist, sdf, cycles):
    """The flip-flop whose output is sum[0], the cycle of the violation (the
    middle of the run), and the lead before the clock edge: the middle of
    the window that the typical setup and hold limits of both edges of its
    data input leave, in whole picoseconds."""
    flop = re.search(r'sg13g2_dfrbpq_1 (\w+) \((?:\s*\.\w+\([^)]*\),)*\s*\.Q\(sum\[0\]\)',
                     netlist.read_text())
    if flop is None:
        raise SystemExit('no flip-flop drives sum[0]')
    cell = re.search(r'\(INSTANCE ' + re.escape(flop[1]) + r'\)(.*?)\n \)', sdf.read_text(), re.S)
    limits = re.findall(r'\(SETUPHOLD \((?:posedge|negedge) D\) \(posedge CLK\) (\([^()]*\)) '
                        r'(\([^()]*\))\)', cell[1] if cell else '')
    if len(limits) != 2:
        raise SystemExit(f'{flop[1]}: no setup and hold limits for both edges of D')
    # A change of D at lead before the edge violates when -hold < lead <
    # setup, for either edge of D; the cells round limits to 10 ps.
    setup = min(triple(s)[1] for s, _ in limits)
    after = max(-triple(h)[1] for _, h in limits)
    if setup - after <= 0.03:
        raise SystemExit(f'{flop[1]}: the setup window is too narrow')
    return {'flip_flop': flop[1], 'cycle': cycles // 2, 'lead_ns': round((setup + after) / 2, 3),
            'window_ns': [round(after, 3), round(setup, 3)]}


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


def sources(pdk, netlist):
    return [BENCH / 'tb.v', BENCH / 'acc.v', netlist, *(pdk / m for m in MODELS)]


def kirimasim(args, tier, checks, sdf, work, defines):
    # The netlist has no `timescale of its own: one compilation unit.
    return [args.kirimasim, f'--tier={tier}', '--single-unit', f'--timing-checks={checks}',
            *(['--negative-timing-checks=on', '-DSDF'] if sdf else []),
            f'--cache-dir={work / "cache"}', f'-DCYCLES={args.cycles}', *defines]


def simulate(args, pdk, netlist, work, with_sdf):
    """Each command's result, the same in every run, and its median time."""
    files = sources(pdk, netlist)
    commands = {}
    for tier in args.tier:
        for sdf in (False, True) if with_sdf else (False,):
            for checks in ('on', 'off'):
                cmd = kirimasim(args, tier, checks, sdf, work, []) + files
                if tier == 'native':
                    run(cmd, work)
                commands[f'kirimasim-{tier}{"-sdf" if sdf else ""}-checks-{checks}'] = cmd
    if args.iverilog:
        iverilog = Path(args.iverilog)
        for sdf in (False, True) if with_sdf else (False,):
            name = 'icarus-sdf' if sdf else 'icarus'
            flags = ['-gspecify', *(['-ginterconnect', '-DSDF'] if sdf else [])]
            run([iverilog / 'iverilog', *flags, f'-DCYCLES={args.cycles}', '-o',
                 work / f'{name}.vvp', *files], work)
            commands[name] = [iverilog / 'vvp', '-n', work / f'{name}.vvp']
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
        cycles, mismatches, first, checksum = results[name].pop()
        runs[name] = {'cycles': int(cycles), 'mismatches': int(mismatches), 'first': int(first),
                      'checksum': checksum,
                      'median_seconds': round(statistics.median(seconds[name]), 2),
                      'runs': args.runs}
    return runs


def violate(args, pdk, netlist, work, plan):
    """The violation on purpose on each tier: its reports, and the result."""
    defines = [f'-DVIOLATE={plan["cycle"]}', f'-DVIOLATE_FF={plan["flip_flop"]}',
               f'-DLEAD={plan["lead_ns"]}']
    edge = (PERIOD * plan['cycle'] + PERIOD // 2) * 1000
    expected = {'scope': f'tb.n.{plan["flip_flop"]}', 'check': '$setuphold',
                'data_ps': edge - round(plan['lead_ns'] * 1000), 'reference_ps': edge}
    found = {}
    for tier in args.tier:
        ran = run(kirimasim(args, tier, 'on', True, work, defines) + sources(pdk, netlist), work)
        result = RESULT.search(ran.stdout)
        reports = []
        scale = {'ps': 1, 'ns': 1000, 'us': 10**6}
        for m in VIOLATION.finditer(ran.stderr):
            reports.append({'scope': m[1], 'check': m[2], 'limit': m[3],
                            'reference': m[4], 'reference_ps': int(m[5]) * scale[m[6]],
                            'data': m[7], 'data_ps': int(m[8]) * scale[m[9]],
                            'limit_ps': int(m[10]) * scale[m[11]]})
        found[tier] = {'reports': reports, 'mismatches': int(result[2]) if result else None,
                       'first': int(result[3]) if result else None,
                       'not_annotated': ran.stderr.count('not annotated'),
                       'warnings': ran.stderr.count('warning:')}
    good = all(len(f['reports']) == 1 and
               all(f['reports'][0][k] == v for k, v in expected.items()) and
               f['first'] == plan['cycle'] - 1 for f in found.values())
    return {**plan, 'expected': expected, 'tiers': found, 'as_expected': good}


def version_of_sta(sta, work):
    (work / 'version.tcl').write_text('')
    ran = run([sta, '-no_init', '-exit', work / 'version.tcl'], work)
    return (ran.stdout or ran.stderr).splitlines()[0].strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--work', type=Path, required=True,
                        help='a directory outside the repository for the cells and the netlist')
    parser.add_argument('--kirimasim', type=Path,
                        default=ROOT / 'build' / 'release' / 'src' / 'driver' / 'kirimasim')
    parser.add_argument('--yosys', default='yosys')
    parser.add_argument('--sta', help='the OpenSTA executable (none: no SDF file)')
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
    if args.sta:
        args.sta = str(Path(args.sta).resolve())
    work = args.work.resolve()
    if work == ROOT or ROOT in work.parents:
        parser.error('the work directory must be outside the repository')
    work.mkdir(parents=True, exist_ok=True)
    pdk = fetch_pdk(work)
    netlist, cells = synthesize(args.yosys, pdk, work)
    versions = {
        'kirimasim': run([args.kirimasim, '--version'], work).stdout.strip(),
        'yosys': run([args.yosys, '-V'], work).stdout.strip(),
        'pdk': f'IHP-Open-PDK {PDK_COMMIT}',
    }
    report = {'versions': versions, 'host': host(), 'cells': sum(cells.values()),
              'by_type': cells}
    if args.sta:
        versions['opensta'] = version_of_sta(args.sta, work)
        items, joined = write_sdf(args.sta, pdk, netlist, work)
        report['sdf'] = {'items': items, 'joined': joined}
    if args.iverilog:
        ran = subprocess.run([str(Path(args.iverilog) / 'iverilog'), '-V'], cwd=work, text=True,
                             capture_output=True, stdin=subprocess.DEVNULL)
        versions['icarus'] = (ran.stdout or ran.stderr).splitlines()[0]
    before = os.getloadavg()[0]
    runs = simulate(args, pdk, netlist, work, bool(args.sta))
    after = os.getloadavg()[0]
    half = (os.cpu_count() or 1) / 2
    report['load'] = {'before': round(before, 2), 'after': round(after, 2),
                      'exploratory': before > half or after > half}
    report['runs'] = runs
    good = (all(r['mismatches'] == 0 for r in runs.values()) and
            len({r['checksum'] for r in runs.values()}) == 1)
    if args.sta:
        report['violation'] = violate(args, pdk, netlist, work,
                                      violation_plan(netlist, work / 'acc.sdf', args.cycles))
        good = good and report['violation']['as_expected']
    print(json.dumps(report, indent=2))
    return 0 if good else 1


if __name__ == '__main__':
    sys.exit(main())
