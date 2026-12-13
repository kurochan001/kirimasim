#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""CLI 2.11 and SCHEDULER_SPEC 3. Preserve results across worker counts."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def run(exe, cwd, *args, status=0):
    p = subprocess.run([exe, *args], cwd=cwd, capture_output=True, timeout=90)
    assert p.returncode == status, (args, p.returncode, p.stdout[-400:], p.stderr[-800:])
    return p.stdout


def options(exe, work):
    (work / 'simple.sv').write_text('module m; initial $display("ok"); endmodule\n')
    flag = '--sim-threads=2'
    for bad in ('', '0', '-1', '+1', 'x', '0x2', '2.0', ' 1', '1 ', '4294967296',
                '18446744073709551616'):
        run(exe, work, '--sim-threads=' + bad, 'simple.sv', status=2)
    for args in ((flag, flag), ('--sim-threads=1', flag), (flag, '--dump-sir'),
                 ('--dump-sir=1', flag), ('parse', flag), (flag, 'parse'),
                 ('inspect', flag), ('lib-create', '--out-dir=tmp', flag)):
        run(exe, work, *args, 'simple.sv', status=2)
    for ok in ('1', '02', '4294967295'):
        assert run(exe, work, '--sim-threads=' + ok, 'simple.sv') == b'ok\n'


def design():
    # Clocked assignments share the clock and input, each with its own
    # destination. Include an NBA whose input is another member's output.
    lines = ['module top;', '  bit clk;', '  logic [15:0] d;']
    for i in range(12):
        lines.append(f'  logic [15:0] q{i};')
    for i in range(12):
        source = 'q0' if i == 11 else 'd'
        lines.append(f"  always_ff @(posedge clk) q{i} <= {source} + 16'd{i};")
    lines.extend(['  initial begin', '    d=0;', '    repeat(12) begin',
                  '      #1 clk=1;', '      #1 clk=0;',
                  '      $display("%0d %0d %0d",q0,q10,q11);',
                  '      d=d+1;', '    end', '  end', 'endmodule', ''])
    return '\n'.join(lines)


def simulate(exe, work, args, model, threads):
    flags = [] if threads is None else [f'--sim-threads={threads}']
    for path in ('signals.vcd', 'out.json', 'tier.jsonl'):
        (work / path).unlink(missing_ok=True)
    out = run(exe, work, *args, *flags, model)
    *lines, stats = out.splitlines()
    assert len(lines) == 12 and lines[-1] == b'11 21 21', lines
    counts = json.loads(stats)
    assert counts['island.member_evals'] >= 144
    events = (work / 'signals.vcd').read_bytes().split(b'$enddefinitions $end', 1)[1]
    code = (work / 'out.json').read_bytes()
    assert json.loads(code)['code']['definitions'] == 'code-2'
    rows = [json.loads(line) for line in (work / 'tier.jsonl').read_text().splitlines()]
    if '--tier=native' in args:
        assert sum(r['native_calls'] for r in rows) >= 144
    return out, events, code, rows


def matrix(exe, work):
    source = 'clock.sv'
    (work / source).write_text(design())
    kind = '--code-coverage=toggle'
    saved = run(exe, work, '--dump-sir=1', kind, source)
    (work / 'clock.sir').write_bytes(saved)
    load = '--load-sir=clock.sir'
    host = os.cpu_count() or 1
    for state in (2, 4):
        for tier in ('--tier=vm', '--tier=native', '--tier-check'):
            args = [tier, f'--state={state}', '--seed=1', '--enable-pass=islands',
                    '--cache-dir=cache', '--wave=signals.vcd', '--coverage=out.json',
                    '--report-tier=tier.jsonl', '--stats=json', kind]
            baseline = simulate(exe, work, args, source, None)
            cache = set((work / 'cache').rglob('model.so'))
            for n, model in ((1, load), (2, source), (host, load), (4294967295, load)):
                actual = simulate(exe, work, args, model, n)
                for key, expected, got in zip(('output and counters', 'VCD', 'coverage', 'tier'),
                                              baseline, actual):
                    assert expected == got, (state, tier, n, model, key)
                assert set((work / 'cache').rglob('model.so')) == cache
            if tier == '--tier=native':
                for fallback in ('--wave-glitches', '--max-wall-time=60'):
                    flags = [*args, fallback]
                    assert simulate(exe, work, flags, load, 1) == simulate(exe, work, flags, load, 4)
            print(state, tier, 'passed', flush=True)
    assert saved == run(exe, work, '--dump-sir=1', kind, source)



def settled_coverage(exe, work):
    # One input feeds seventeen independent writers and a final XOR. The
    # intermediate bits and the result each rise and fall once. No activity
    # within a slot belongs in the toggle counts (P12 M3, P7 M4).
    names = [f'x{i}' for i in range(17)]
    for assignment in ('assign', 'always_comb'):
        statements = [f'  {assignment} {n} = d;' for n in names]
        model = ['module top;', '  bit d, y, ' + ', '.join(names) + ';', *statements,
                 '  ' + assignment + ' y = ' + ' ^ '.join(names) + ';',
                 '  initial begin',
                 '    #1 d=1; #1 $display("%b",y);',
                 '    d=0; d=1; #1 d=0; #1 $display("%b",y);',
                 '  end', 'endmodule', '']
        (work / 'fanout.sv').write_text('\n'.join(model))
        for kinds in ('toggle', 'line,branch,toggle'):
            flag = '--code-coverage=' + kinds
            saved = run(exe, work, '--dump-sir=1', flag, 'fanout.sv')
            (work / 'fanout.sir').write_bytes(saved)
            args = [flag, '--cache-dir=cache', '--enable-pass=islands', '--coverage=out.json',
                    '--stats=json', '--load-sir=fanout.sir']
            for mode in ('--tier=vm', '--tier=native', '--tier-check'):
                for n in (1, 4):
                    (work / 'out.json').unlink(missing_ok=True)
                    out = run(exe, work, mode, f'--sim-threads={n}', *args)
                    assert out.splitlines()[:2] == [b'1', b'0'], out[:80]
                    counts = (work / 'out.json').read_bytes()
                    if mode == '--tier=vm' and n == 1:
                        reference = counts
                        points = json.loads(counts)['code']['points']
                        toggles = [p for p in points if p['kind'] == 'toggle']
                        assert len(toggles) == 2 * (len(names) + 2)
                        assert all(p['count'] == 1 for p in toggles), toggles
                    assert counts == reference, (assignment, kinds, mode, n)
                    if n == 1:
                        serial = out
                    else:
                        assert out == serial, (assignment, kinds, mode)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--kirimasim', type=Path, required=True)
    binary = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory() as directory:
        options(binary, Path(directory))
        matrix(binary, Path(directory))
        settled_coverage(binary, Path(directory))
