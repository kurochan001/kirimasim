#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check clocking events at the change and publication at the skew (9.4.2, 14.13)."""

import argparse
import itertools
from pathlib import Path
import re
import subprocess
import tempfile


# 9.4.2: posedge, negedge, either edge and a change including X <-> Z.
RISE = {'01', '0x', '0z', 'x1', 'z1'}
FALL = {'10', '1x', '1z', 'x0', 'z0'}
EDGES = {'posedge': RISE, 'negedge': FALL, 'edge': RISE | FALL,
         '': RISE | FALL | {'xz', 'zx'}}
STEPS = list(itertools.product('01xz', '01xz', '01xz', ('=', '<=')))


def expected(state):
    def bit(x):
        return '0' if state == 2 and x in 'xz' else x

    for kind, edges in EDGES.items():
        for index, (old, new, gate, _) in enumerate(STEPS, 1):
            if gate == '1' and bit(old) + bit(new) in edges:
                for lane in (0, 1):
                    yield f'{lane} {kind or "any"} {index - 1} {index}'


def lane(index, clock, declaration):
    lines = [f'module lane{index};', declaration, 'logic [2:0] gate;',
             'int data;']
    for kind in EDGES:
        name = kind or 'any'
        lines.extend([
            f'  clocking cb_{name} @({kind} {clock} iff gate);',
            '    input #1step early = data;',
            '    input #0 late = data;',
            '  endclocking',
            f'  always @(cb_{name}) $display("{index} {name} %0d %0d",',
            f'      cb_{name}.early, cb_{name}.late);',
        ])
    lines.append('  initial begin')
    for i, (old, new, gate, op) in enumerate(STEPS, 1):
        # The setup transition never qualifies. At the tested transition
        # the high bit alone can enable it. Reverse the gate immediately,
        # before the block publishes. For NBA the three writes commit in
        # order in the same slot.
        after = 0 if gate == '1' else 4
        lines += [f"    #1 gate = 0; {clock} = 1'b{old};",
                  f"    #1 gate {op} 3'b{gate}00; {clock} {op} 1'b{new};",
                  f"    gate {op} 3'd{after}; data {op} {i};"]
        if index:
            lines.append('    bus[0] = ~bus[0];')
    return '\n'.join(lines + ['    #1;', '  end', 'endmodule', ''])


def circuit():
    return (lane(0, 'clk', 'logic clk;') + lane(1, 'bus[65]', 'logic [65:0] bus = 0;')
            + 'module top; lane0 low(); lane1 high(); endmodule\n')


# A rejected edge must not advance ##2. Use a collapsed net as the
# condition in two sibling instances with different qualifying edges.
DRIVES = """module sink(input wire clk, input wire [1:0] en, output bit q);
  clocking cb @(posedge clk iff en[1] && !en[0]);
    output q;
  endclocking
  initial cb.q <= ##2 1;
endmodule
module top;
  bit clk;
  bit [1:0] en;
  wire a, b;
  sink first(clk, en, a);
  sink second(clk, {en[0], en[1]}, b);
  initial begin
    en = 2; #1 clk = 1; #1 clk = 0;
    $display("%b%b", a, b);
    en = 1; #1 clk = 1; #1 clk = 0;
    $display("%b%b", a, b);
    en = 3; #1 clk = 1; #1 clk = 0;
    $display("%b%b", a, b);
    en = 2; #1 clk = 1; #1 clk = 0;
    $display("%b%b", a, b);
    en = 1; #1 clk = 1; #1 clk = 0;
    $display("%b%b", a, b);
  end
endmodule
"""


def feedback():
    # An output can share storage with the clock (14.16). In the disjoint
    # case the drive changes a different bit and cannot retrigger the event.
    # In the overlapping case the Re-NBA drive produces one more edge.
    declarations, instances, expected_rows = [], [], []
    for i, (direction, pos, same, skew, op) in enumerate(itertools.product(
            ('output', 'inout'), (0, 65), (False, True), (0, 2), ('=', '<='))):
        dest = pos if same else 65 - pos
        instances.append(f'  lane{i} u{i}();')
        declarations.append(f"""module lane{i};
  logic [65:0] pins = 0;
  int seen;
  clocking c @(edge pins[{pos}]);
    default input #0 output #{skew};
    {direction} drive = pins[{dest}];
  endclocking
  always @(c) seen++;
  initial begin
    c.drive <= ##1 {int(not same)};
    #1 pins[{pos}] {op} 1;
    #4 $display("{i} %b%b %0d", pins[65], pins[0], seen);
  end
endmodule""")
        expected_rows.append(f'{i} 00 2' if same else f'{i} 11 1')
    return ('\n'.join([*declarations, 'module top;', *instances, 'endmodule', '']),
            sorted(expected_rows))


def check_feedback(exe, work):
    src, model = work / 'feedback.sv', work / 'feedback.sir'
    design, want = feedback()
    src.write_text(design)
    model.write_text(run(exe, work, '--dump-sir=1', src.name))
    for route in (src.name, '--load-sir=feedback.sir'):
        if route.startswith('--load'):
            src.unlink()
        for state in (2, 4):
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                got = run(exe, work, f'--state={state}', tier, route).splitlines()
                assert sorted(got) == want, (route, state, tier, sorted(got), want)


def run(exe, work, *args, status=0):
    res = subprocess.run([exe, '--cache-dir=cache', *args], cwd=work, capture_output=True,
                         timeout=90, text=True)
    assert res.returncode == status, (args, res.returncode, res.stderr[:1200])
    return res.stdout


def check(exe, work):
    source = work / 'top.sv'
    model = work / 'top.sir'
    for design in (circuit(), DRIVES):
        source.write_text(design)
        saved = run(exe, work, '--dump-sir=1', source.name)
        model.write_text(saved)
        for route in (source.name, '--load-sir=top.sir'):
            if route.startswith('--load'):
                source.unlink()
            for state in (2, 4):
                want = (['00', '00', '00', '10', '11'] if design == DRIVES
                        else sorted(expected(state)))
                for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                    got = run(exe, work, f'--state={state}', tier, route).splitlines()
                    if design != DRIVES:
                        got.sort()
                    assert got == want, (route, state, tier, got[:10], want[:10])
        ids = re.findall(r'\bcondition=(\d+)', saved)
        assert len(set(ids)) > 1, ids
        for wrong in ('4000000000', ids[-1]):
            assert wrong != ids[0]
            model.write_text(saved.replace('condition=' + ids[0], 'condition=' + wrong, 1))
            run(exe, work, '--load-sir=top.sir', status=2)

    # The guard can read the bit whose write triggered this event, and
    # packed fields of other variables. Both reads must be current.
    source.write_text("""module top;
  struct packed { logic enabled; bit [2:0] rest; } g;
  bit [65:0] ck;
  int v, seen;
  clocking c @(posedge ck[65] iff g.enabled && ck[65]);
    input #0 v;
  endclocking
  always @(c) seen += c.v;
  initial begin
    #1 g.enabled = 1; v = 2; ck[65] = 1; g.enabled = 0;
    #1 ck[65] = 0;
    #1 v = 4; ck[65] = 1; g.enabled = 1;
    #1 ck[65] = 0;
    #1 ck[65] <= 1; g.enabled <= 0;
    #1 $display("%0d", seen);
  end
endmodule
""")
    assert run(exe, work, '--tier-check', '--code-coverage=expression',
               '--coverage=report.json', source.name) == '6\n'

    for expr in ('gate[index]', 'f()', 'child.gate'):
        source.write_text(f"""module leaf; bit gate; endmodule
module top;
  bit clk;
  logic [1:0] gate;
  int index;
  leaf child();
  function automatic logic f(); return gate[0]; endfunction
  clocking cb @(posedge clk iff {expr}); endclocking
endmodule
""")
        run(exe, work, source.name, status=2)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path)
    args = parser.parse_args()
    if not args.kirimasim:
        print(circuit(), end='')
        return
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), Path(tmp))
        check_feedback(args.kirimasim.resolve(), Path(tmp))
    print('Clocking input samples and pending drives matched the qualified events')


if __name__ == '__main__':
    main()
