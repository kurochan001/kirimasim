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


# A write to the whole vector may match the rising and falling terms,
# including a duplicate rising term. The last term uses separate storage.
# All terms must advance a single counter. Two writes at time 6 contribute
# two events even though the second also satisfies two terms.
COUNTERS = """module top;
  bit [65:0] clk = 1;
  bit en, other;
  bit [3:0] due;
  clocking c @(posedge clk[65] iff en or negedge clk[0],
               posedge clk[65] or edge other iff en);
    output due;
  endclocking
  initial begin
    c.due[0] <= ##1 1;
    c.due[1] <= ##2 1;
    c.due[2] <= ##3 1;
    c.due[3] <= ##4 1;
    #1 en = 1; clk = 66'b1 << 65;
    #1 $display("%b", due);
    #1 en = 0; other = 1; clk = 1;
    #1 $display("%b", due);
    #1 en <= 1; other <= 0; en <= 0;
    #1 $display("%b", due);
    en = 1; clk <= 0; clk <= 66'b1 << 65;
    #1 $display("%b", due);
  end
endmodule
"""


LIST_STEPS = list(itertools.product(STEPS, range(3)))


def event_list():
    # Permute the active and quiet terms in the two spellings of 9.4.2.1.
    # Alternate a separate signal and two bits of one packed object.
    lines = ['module top;', '  logic [65:0] bus;', '  logic alt;',
             '  logic [2:0] gate;', '  int data;']
    terms = ['posedge bus[65] iff gate[0]', 'negedge alt iff gate[1]',
             'bus[0] iff gate[2]']
    for n, order in enumerate(itertools.permutations(terms)):
        sep = ', ' if n % 2 else ' or '
        lines += [f'  clocking c{n} @({sep.join(order)});',
                  '    input #1step before_change = data;',
                  '    input #0 after_change = data;',
                  '  endclocking',
                  f'  always @(c{n}) $display("{n} %0d %0d",',
                  f'      c{n}.before_change, c{n}.after_change);']
    lines.append('  initial begin')
    for i, ((old, new, gate, op), bit) in enumerate(LIST_STEPS, 1):
        pin = ('bus[65]', 'alt', 'bus[0]')[bit]
        lines += [f"    #1 gate = 0; {pin} = 1'b{old};",
                  f"    #1 gate[{bit}] {op} 1'b{gate}; {pin} {op} 1'b{new};",
                  f"    gate {op} '1; data {op} {i};"]
    return '\n'.join(lines + ['    #1;', '  end', 'endmodule', ''])


def list_samples(state):
    for i, ((old, new, gate, _), bit) in enumerate(LIST_STEPS, 1):
        change = old + new
        if state == 2:
            change = change.replace('x', '0').replace('z', '0')
        edges = (RISE, FALL, EDGES[''])[bit]
        if gate == '1' and change in edges:
            for lane in range(6):
                yield f'{lane} {i - 1} {i}'


def check_lists(exe, work):
    src, model = work / 'list.sv', work / 'list.sir'
    for design in (event_list(), COUNTERS):
        src.write_text(design)
        saved = run(exe, work, '--dump-sir=1', src.name)
        assert 'alternatives=' in saved
        model.write_text(saved)
        for route in (src.name, '--load-sir=list.sir'):
            if route.startswith('--load'):
                src.unlink()
            for state in (2, 4):
                want = (['0001', '0001', '0011', '1111'] if design == COUNTERS
                        else sorted(list_samples(state)))
                for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                    got = run(exe, work, f'--state={state}', tier, route).splitlines()
                    if design != COUNTERS:
                        got.sort()
                    assert got == want, (route, state, tier, got[:12], want[:12])
        prefix, tail = saved.split('alternatives=', 1)
        assert 'condition=' in tail
        model.write_text(prefix + 'alternatives=' +
                         re.sub(r'\bcondition=\d+', 'condition=4000000000', tail, count=1))
        run(exe, work, '--load-sir=list.sir', status=2)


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


def step_design(precision, op):
    # A delay in the coarser scope could round to zero or hundreds of
    # ticks. The #1step drive is due one global tick after maturity.
    return f"""module producer(input bit clk);
  timeunit 1ns; timeprecision {precision};
  bit a, b, early;
  wire n;
  clocking c @(posedge clk);
    default input #1step output #1step;
    inout a;
    output #1step b, n;
    output #0 early;
  endclocking
  initial begin
    c.a <= 1;
    c.b <= ##2 1;
    c.n <= ##2 1;
    c.early <= 1;
  end
  always @(c) $display("sample %b", c.a);
endmodule
module top;
  timeunit 1fs; timeprecision 1fs;
  bit ck;
  producer p(ck);
  initial begin
    #1 ck {op} 1;
    #1 $display("first %b%b%b", p.early, p.a, p.b);
    #1 $display("next %b%b%b", p.early, p.a, p.b);
    ck {op} 0;
    #1 ck {op} 1;
    #1 $display("due %b%b", p.a, p.b);
    #1 $display("last %b%b%b", p.a, p.b, p.n);
  end
endmodule
"""


def check_step(exe, work):
    src, model = work / 'step.sv', work / 'step.sir'
    want = ['sample 0', 'first 100', 'next 110', 'sample 1', 'due 10', 'last 111']
    for precision, op in itertools.product(('1fs', '1ps', '1ns'), ('=', '<=')):
        src.write_text(step_design(precision, op))
        model.write_text(run(exe, work, '--dump-sir=1', src.name))
        for route in (src.name, '--load-sir=step.sir'):
            if route.startswith('--load'):
                src.unlink()
            for state in (2, 4):
                for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                    got = run(exe, work, f'--state={state}', tier, route).splitlines()
                    assert got == want, (precision, op, route, state, tier, got)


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

    # A condition reads any static signal, here with a run-time index and in
    # another instance, when the clock changes (9.4.2.3, 14.3). A call is
    # unsupported.
    for expr, status in (('gate[index]', 0), ('child.gate', 0), ('f()', 2)):
        source.write_text(f"""module leaf; bit gate; endmodule
module top;
  bit clk;
  logic [1:0] gate;
  int index, seen;
  leaf child();
  function automatic logic f(); return gate[0]; endfunction
  clocking cb @(posedge clk iff {expr}); endclocking
  always @(cb) seen += 1 << $time;
  initial begin
    #1 clk = 1;
    #1 clk = 0; gate = 2'b01; child.gate = 1;
    #1 clk = 1;
    #1 clk = 0; index = 1; child.gate = 0;
    #1 clk = 1;
    #1 clk = 0; gate = 2'b11; child.gate = 1;
    #1 clk = 1;
    #1 $display("%0d", seen);
  end
endmodule
""")
        for options in (('--tier-check',), ()):
            printed = run(exe, work, *options, source.name, status=status)
            assert status or printed == f'{(1 << 3) + (1 << 7)}\n', (expr, printed)


# Distinguish static initialization, the start of each slot, the
# committed NBA values, and lookback into a gap between events (14.13).
TICKS = (0, 1, 3, 9, 10, 17, 23)


def expression_lane(lane, width, op):
    high = 1 << (width - 1)
    mask = 2 * high - 1
    values = [((high + 13 * lane + j * 17) & mask, (3 * j + lane) % width, j - 4)
              for j in range(len(TICKS) + 1)]
    lines = [f'module expr{lane};', '  bit clk;',
             f"  logic [{width-1}:0] bus={width}'d{values[0][0]};",
             f'  int index={values[0][1]}, data={values[0][2]};',
             '  clocking cb @(posedge clk);']
    args = []
    skews = ('1step', 0, 2, 7)
    for k, skew in enumerate(skews):
        for name, expr in [('word', '~bus'), ('pick', 'bus[index]'),
                           ('part', f'{{bus[0],bus[{width-1}]}}'),
                           ('sum', 'data * 3 + 1'), ('span', 'bus[index +: 1]'),
                           ('choose', 'data[0] ? bus : ~bus')]:
            lines.append(f'    input #{skew} {name}{k} = {expr};')
            args.append(f'cb.{name}{k}')
    fields = ' '.join(['%0d'] * len(args))
    lines += ['  endclocking', f'  always @(cb) $display("{lane} %0d {fields}", $time,',
              '    ' + ', '.join(args) + ');', '  initial begin']
    expected = []
    last = 0
    for i, tick in enumerate(TICKS):
        value, index, data = values[i+1]
        lines += [f'    #{tick-last} clk = 0;',
                  f"    bus {op} {width}'d{value}; index {op} {index};",
                  f'    clk {op} 1; data {op} {data};']
        row = [lane, tick]
        for skew in skews:
            step = i if skew == '1step' else sum(t <= tick-skew for t in TICKS)
            word, select, d = values[step]
            bit = (word >> select) & 1
            pair = 2 * (word & 1) + (word >> (width-1))
            row.extend([mask ^ word, bit, pair, 3*d + 1, bit, word if d % 2 else mask ^ word])
        expected.append(' '.join(map(str, row)))
        last = tick
    return '\n'.join(lines + ['    #1;', '  end', 'endmodule']), expected


def check_expressions(exe, work):
    src, model = work / 'input.sv', work / 'input.sir'
    design, expected, instances = [], [], []
    for i, (width, op) in enumerate(itertools.product((1, 7, 32, 63, 64, 65, 129, 257), ('=', '<='))):
        lane, rows = expression_lane(i, width, op)
        design.append(lane)
        expected.extend(rows)
        instances.append(f'  expr{i} u{i}();')
    src.write_text('\n'.join(design + ['module top;', *instances, 'endmodule\n']))
    saved = run(exe, work, '--dump-sir=1', src.name)
    assert 'expression=' in saved and 'ClockingSource' in saved
    model.write_text(saved)
    want = sorted(expected)
    for route in (src.name, '--load-sir=input.sir'):
        if route.startswith('--load'):
            src.unlink()
        for state in (2, 4):
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                got = sorted(run(exe, work, f'--state={state}', tier, route).splitlines())
                if got != want:
                    bad = next((p for p in zip(want, got) if p[0] != p[1]), ())
                    raise AssertionError((route, state, tier, len(got), len(want), bad))
    model.write_text(re.sub(r'\bexpression=\d+', 'expression=4000000000', saved, count=1))
    run(exe, work, '--load-sir=input.sir', status=2)

    src.write_text("""module top;
  bit clk;
  logic [64:0] bus = {1'bz, 63'd1, 1'bx};
  clocking cb @(posedge clk);
    input #1step mixed = {bus[0],bus[64]};
    input #0 inverted = ~bus;
    input #0 wide = {bus, bus};
  endclocking
  always @(cb) $display("%b %b %b", cb.mixed, cb.inverted[64], cb.wide[129:128]);
  initial begin
    #1 clk = 1; bus <= {1'bx, 1'bz, 63'd5};
    #1 clk = 0;
    #1 clk = 1; bus <= 0;
  end
endmodule
""")
    assert run(exe, work, '--tier-check', src.name) == 'xz x xz\n1x 1 00\n'
    for expr in ('f()', 'd++'):
        src.write_text(f"""module top;
  bit clk; int d;
  function automatic int f(); return d; endfunction
  clocking cb @(posedge clk); input sample = {expr}; endclocking
endmodule
""")
        run(exe, work, src.name, status=2)


def check_hierarchy(exe, work):
    # 14.5. Every scope has the same leaf names but different values.
    # The selector is in one instance and the selected bit in another.
    design = []
    instances = []
    expected = []
    for i, (kind, width, op) in enumerate(itertools.product(
            ('module', 'interface'), (2, 32, 65, 129), ('=', '<='))):
        design += [f'{kind} bank{i};', f'  logic [{width-1}:0] word = 0;',
                   '  int index = 0;', f'end{kind}', f'module fixture{i};',
                   '  bit clk;', f'  bank{i} a();', f'  bank{i} b();',
                   '  clocking cb @(posedge clk);',
                   f'    input #0 pair = {{a.word[b.index], b.word[{width-1}]}};',
                   '    input #1step total = a.word + b.word;',
                   '    input #2 previous = a.word ^ b.word;', '  endclocking',
                   f'  always @(cb) $display("{i} %0d %0d %0d %0d", $time,',
                   '         cb.pair, cb.total, cb.previous);', '  initial begin']
        last_a, last_b = 0, 0
        mask = (1 << width) - 1
        for j, select in enumerate((1, width-1, 0, width//2, width-2)):
            a = ((1 << select) ^ (i * 33 + 7 * j)) & mask
            b = ((i + j) % 2 << (width-1)) | ((j + i) & (mask >> 1))
            design += [f"    #1 a.word {op} {width}'d{a}; clk {op} 1;",
                       f"    b.word {op} {width}'d{b}; b.index {op} {select}; #1 clk=0;"]
            pair = 2*((a >> select) & 1) + (b >> (width-1))
            expected.append(f'{i} {2*j+1} {pair} {(last_a+last_b) & mask} {last_a ^ last_b}')
            last_a, last_b = a, b
        design.extend(['  end', 'endmodule'])
        instances.append(f'  fixture{i} f{i}();')
    src, model = work / 'hier.sv', work / 'hier.sir'
    src.write_text('\n'.join(design + ['module top;', *instances, 'endmodule\n']))
    model.write_text(run(exe, work, '--dump-sir=1', src.name))
    for route in (src.name, '--load-sir=hier.sir'):
        if route.startswith('--load'):
            src.unlink()
        for state in (2, 4):
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                got = run(exe, work, f'--state={state}', tier, route).splitlines()
                assert sorted(got) == sorted(expected), (route, state, tier, got[:10])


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
        check_lists(args.kirimasim.resolve(), Path(tmp))
        check_step(args.kirimasim.resolve(), Path(tmp))
        check_expressions(args.kirimasim.resolve(), Path(tmp))
        check_hierarchy(args.kirimasim.resolve(), Path(tmp))
    print('Clocking input samples and pending drives matched the qualified events')


if __name__ == '__main__':
    main()
