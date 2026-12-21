#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate edge histories for sampled-value functions (16.9.3, P16 M1)."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile

# Each pair gives (gate, select) at one edge. Commas within a row
# separate edges at the same simulation time.
TIMES = [
    [('0', 0)], [('1', 1)], [('x', 1)], [('z', 1)],
    [('1', 0)], [('0', 1)], [('1', 1), ('0', 0)],
    [('0', 0), ('1', 1)], [('1', 1), ('1', 1)],
    [('0', 1)], [('1', 0)], [('1', 1)], [('1', 1)],
]


def histories(initial, offset):
    """Filter times independently, then index each resulting sequence."""
    columns = {'all': [], 'gate': [], 'select': [], 'both': [], 'any': []}
    for t, edges in enumerate(TIMES):
        before = {k: v[-1] if v else initial for k, v in columns.items()}
        data = offset + t
        for name, predicate in [
            ('all', lambda g, s: True),
            ('gate', lambda g, s: g == '1'),
            ('select', lambda g, s: s),
            ('both', lambda g, s: g == '1' and s),
            ('any', lambda g, s: g == '1' or s),
        ]:
            if any(predicate(*e) for e in edges):
                columns[name].append(data)

        def past(name, depth=1):
            samples = columns[name]
            return samples[-depth] if len(samples) >= depth else initial
        live = data + 100
        previous = past('both')
        observed = [past('all'), past('gate'), past('gate', 3), past('select'),
                    previous, past('both', 2), past('any'), past('both', 1024),
                    int(live == previous), int(live != previous),
                    int(live % 2 > previous % 2), int(live % 2 < previous % 2)]
        yield before, observed


def lane(name, positive, offset):
    initial = offset - 7
    edge, rise, idle = ('posedge', 1, 0) if positive else ('negedge', 0, 1)
    clk = f'@({edge} clk)'
    reference = '$past(d,1,gate)' if positive else f'$past(d,1,gate,{clk})'
    qualified = f'@({edge} clk iff sel)'
    both = f'@({edge} clk iff sel && gate)'
    probes = [
        f'$past(d,1,,{clk})', f'$past(d,1,gate,{clk})', f'$past(d,3,gate,{clk})',
        f'$past(d,1,,{qualified})', f'$past(d,1,gate,{qualified})',
        f'$past(d,2,gate && sel,{clk})', f'$past(d,,gate || sel,{clk})',
        f'$past(d,1024,gate,{qualified})', f'$stable(d,{both})', f'$changed(d,{both})',
        f'$rose(d[0],{both})', f'$fell(d[0],{both})',
    ]
    checks = []
    for t, (edges, (before, expected)) in enumerate(zip(TIMES, histories(initial, offset))):
        data = offset + t
        # Change the gate just before the edge and undo it immediately.
        # Change d after the Preponed sample and before the edge too.
        checks.append(f'd={data}; want={before["gate"]}; skip={t % 3 == 1:d}; #1 d={data + 100};')
        for i, (g, s) in enumerate(edges):
            if i:
                checks.append(f'#0 clk={idle}; pulse=0; #0;')
            checks.append(f"gate=1'b{g}; sel={s}; clk={rise}; pulse=1; gate=0; sel=0;")
        checks.append(f'#1 clk={idle}; pulse=0;')
        # Inferred clock calls do not execute at skipped edges. Their
        # history still includes all qualifying samples at those times.
        if t % 3 != 1:
            checks.append(f'if (observed !== {before["gate"]}) $fatal(1,"inferred {t}");')
        if any(s for _, s in edges):
            checks.append(f'if (filtered !== {before["both"]}) $fatal(1,"filtered {t}");')
        checks.append('check_history(' + ','.join(map(str, [t, *expected])) + ');')
    args = ','.join(f'v{i}' for i in range(len(probes)))
    tests = '\n    '.join(
        f'if ({p} !== v{i}) $fatal(1,"{name} tick %0d field {i}", tick);'
        for i, p in enumerate(probes))
    body = '\n    '.join(checks)
    return f"""module {name};
  bit clk={idle}, sel, skip, pulse;
  logic gate;
  int d={initial}, want, observed, filtered, success_count;
  always {clk} if (!skip) observed=$past(d,1,gate);
  always {qualified} filtered=$past(d,1,gate);
  assert property (@(posedge pulse) {reference} == want)
    success_count++; else $fatal(1,"{name} property");
  task automatic check_history(input int tick, {args});
    {tests}
  endtask
  initial begin
    {body}
    if (success_count == 0) $fatal(1,"{name} no attempts");
    $display("{name} ok");
  end
endmodule
"""


def circuit():
    # NBA publication can test a clock when no user process is running.
    # A known one in a vector makes its truth known even beside X.
    return lane('up', True, 20) + lane('down', False, 41) + """module top;
  up a(), b();
  down c();
  int d=9;
  logic [1:0] mask;
  bit clk;
  initial begin
    d=33;
    #1 mask=2'b1x; d=41; clk<=1;
    #1 clk=0;
    if ($past(d,1,mask,@(posedge clk)) !== 33) $fatal(1,"NBA open");
    #1 mask=2'b0z; clk<=1;
    #1 clk=0;
    if ($past(d,1,mask,@(posedge clk)) !== 33) $fatal(1,"NBA closed");
  end
endmodule
"""


def run(exe, work, *flags, expect=0):
    p = subprocess.run([exe, *flags], cwd=work, capture_output=True, timeout=120)
    assert p.returncode == expect, (flags, p.returncode, p.stdout[-240:], p.stderr[-490:])
    return p.stdout


def check(exe, work):
    (work / 'top.sv').write_text(circuit())
    # A history cannot retain an automatic local after its caller returns.
    (work / 'automatic.sv').write_text("""module top;
  int d; bit clk;
  initial begin
    automatic bit flag=1;
    $display($past(d,1,flag,@(posedge clk)));
  end
endmodule
""")
    run(exe, work, 'automatic.sv', expect=2)
    for covered in (False, True):
        kinds = ['--code-coverage=expression'] if covered else []
        saved = run(exe, work, '--dump-sir=1', *kinds, 'top.sv')
        assert re.search(rb'guards=\[\d+,\d+\]', saved)
        model = work / 'top.sir'
        model.write_bytes(saved)
        for state in (2, 4):
            flags = [f'--state={state}', '--cache-dir=cache', *kinds]
            if covered:
                flags.append('--coverage=counts.json')
            for route in ('--tier=vm', '--tier=native', '--tier-check'):
                for design in ('top.sv', '--load-sir=top.sir'):
                    result = run(exe, work, *flags, route, design)
                    assert sorted(result.splitlines()) == [b'down ok', b'up ok', b'up ok']
                    if covered:
                        rows = json.loads((work / 'counts.json').read_bytes())['code']['unmeasured']
                        assert any(r['reason'] == 'timing-control' for r in rows), rows
        # A foreign ID or a list longer than the event and the gate cannot
        # be accepted on replay. Keep the rest of the model intact.
        for replacement in (b'guards=[4000000000]', rb'guards=[\1,\1,\1]'):
            bad = re.sub(rb'guards=\[(\d+)\]', replacement, saved, count=1)
            assert bad != saved
            model.write_bytes(bad)
            run(exe, work, *kinds, '--coverage=invalid.json', '--load-sir=top.sir', expect=2)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path)
    args = parser.parse_args()
    if not args.kirimasim:
        print(circuit(), end='')
        return
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), Path(tmp))
    print('Sample histories matched the filtered edge sequences')


if __name__ == '__main__':
    main()
