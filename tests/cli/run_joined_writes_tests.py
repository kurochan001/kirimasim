#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""An event control sees an assignment whole (IEEE 1800-2023 9.4.2, 10.4).

An assignment to a structure, an array or a concatenation writes several
places. Each design changes two of them, a and b, together, and watches them
with one kind of event control, so a count tells whether the control was
evaluated between the two writes. The axes: the target, the assignment, the
place of the statement and the control. The expected counts are worked out
from the values that a and b have, which are never different.
"""
import argparse
import itertools
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

# The declarations, the target, its value from v, and what a and b are.
TARGETS = {
    'structure': ('typedef struct { logic a; int n; logic b; } p_t; p_t s;',
                  's', "'{v, 7, v}", 's.a', 's.b'),
    'member': ('typedef struct { logic a, b; } p_t; typedef struct { int n; p_t p; } q_t; q_t s;',
               's.p', "'{v, v}", 's.p.a', 's.p.b'),
    'packed': ('struct packed { logic a, b; } s;', 's', '{v, v}', 's.a', 's.b'),
    'array': ('logic s[3];', 's', "'{v, v, v}", 's[0]', 's[2]'),
    'structures': ('typedef struct { logic a, b; } p_t; p_t s[2];',
                   's', "'{'{v, v}, '{v, v}}", 's[1].a', 's[0].b'),
    'concatenation': ('logic x, y;', '{x, y}', '{v, v}', 'x', 'y'),
    'bits': ('logic [3:0] x;', '{x[0], x[3]}', '{v, v}', 'x[3]', 'x[0]'),
    'element': ('logic [1:0] x[4]; int i = 2;', '{x[i], x[i + 1]}', '{4{v}}', 'x[2][0]', 'x[3][1]'),
    'nested': ('logic x, y, z;', '{x, {z, y}}', '{3{v}}', 'x', 'y'),
    'stream': ('logic x, y;', '{>>{x, y}}', '{v, v}', 'x', 'y'),
    'real': ('typedef struct { real r; logic b; } p_t; p_t s;', 's', "'{v ? 1.5 : 0.0, v}",
             '(s.r > 1.0)', 's.b'),
}
ASSIGNMENTS = {
    'blocking': '{t} = {e};',
    'nonblocking': '{t} <= {e};',
    'blocking_delay': '{t} = #1 {e};',
    'nonblocking_delay': '{t} <= #1 {e};',
    'nonblocking_event': '{t} <= @(go) {e};',
}
# What counts, and the count when a and b change together from 0 to 1 twice
# and back once. A control that sees one of them alone counts more or less.
CONTROLS = {
    'iff': ('always @({a} iff {b}) count++;', 2),
    'iff_edge': ('always @(posedge {a} iff !{b}) count++;', 0),
    'expression': ('always @({a} && !{b}) count++;', 0),
    'difference': ('always @(posedge ({a} ^ {b})) count++;', 0),
    'or': ('always @({a} iff !{b} or {b} iff !{a}) count++;', 1),
    'wait': ('initial forever begin wait ({a} != {b}) count++; #1; end', 0),
    'function': ('function automatic logic f(); return {a} != {b}; endfunction\n'
                 '  always @(f()) count++;', 0),
}
PLACES = {
    'initial': '''  initial begin
{steps}
  end
''',
    'task': '''  task automatic put(input logic v);
    {one}
  endtask
  initial begin
{calls}
  end
''',
    'always': '''  event set; logic v;
  always @(set) {one}
  initial begin
{sets}
  end
''',
}


def design(target, assignment, place, control):
    declare, name, value, a, b = TARGETS[target]
    write = ASSIGNMENTS[assignment]
    text, count = CONTROLS[control]
    one = write.format(t=name, e=value)
    go = " go = !go;" if '@(go)' in write else ''
    values = ('0', '1', '0', '1')
    clear = ['', ' count = 0;', '', '']
    literal = [write.format(t=name, e=value.replace('v', f"1'b{v}")) for v in values]
    # The first value takes the place of x: it is not counted.
    after = [f' #1{go} #5{c}' for c in clear]
    steps = [f'    {x}{w};' if not w.endswith(';') else f'    {x}{w}'
             for x, w in zip(literal, after[1:] + [after[0]])]
    calls = [f"    put({v});{w}" + ('' if w.endswith(';') else ';')
             for v, w in zip(values, after[1:] + [after[0]])]
    sets = [f"    v = {v}; ->set;{w}" + ('' if w.endswith(';') else ';')
            for v, w in zip(values, after[1:] + [after[0]])]
    body = PLACES[place].format(one=one, steps='\n'.join(steps), calls='\n'.join(calls),
                                sets='\n'.join(sets))
    return (f'module top;\n  {declare}\n  int count; logic go = 0;\n'
            f'  {text.format(a=a, b=b)}\n{body}'
            f'  final $display("%0d", count);\nendmodule\n', count)


# The writes of a net of a user-defined nettype, which changes as a whole
# (6.6.7), and what stays apart: two assignments, and an event control
# without an expression.
FIXED = {
    'nettype': ('''
typedef struct { logic a, b; } p_t;
nettype p_t net_t;
function automatic p_t first(input p_t d[]); return d[0]; endfunction
nettype p_t resolved_t with first;
module top;
  logic v = 0; net_t n; resolved_t r; int count;
  assign n = '{v, v};
  assign r = '{v, v};
  always @(n.a ^ n.b) count++;
  always @(posedge (r.a ^ r.b)) count++;
  always @(n.a iff !n.b) count += 100;
  always @(r.a iff !r.b) count += 100;
  initial begin
    #1 count = 0; repeat (4) #1 v = !v;
    #1 $display("%0d", count);
  end
endmodule
''', ['400']),
    'two_assignments': ('''
module top;
  logic x = 0, y = 0; int count;
  always @(x iff !y) count++;
  initial begin
    #1 begin x = 1; y = 1; end
    #1 begin x <= 0; y <= 0; end
    #1 begin {x, y} = 2'b11; end
    #1 $display("%0d", count);
  end
endmodule
''', ['1']),
    'continuous': ('''
module top;
  logic v = 0, x, y; wire p, q; int count;
  assign {x, y} = {2{v}};
  assign {p, q} = {2{v}};
  always @(x iff y) count++;
  always @(p iff q) count += 100;
  always @(x iff !y) count++;
  always @(posedge (p ^ q)) count += 1000;
  initial begin
    #1 count = 0; repeat (4) #1 v = !v;
    #1 $display("%0d", count);
  end
endmodule
''', ['204']),
    'class': ('''
module top;
  class c; logic a, b; endclass
  c o = new; int count;
  always @(o.a iff o.b) count++;
  initial begin
    {o.a, o.b} = 2'b00;
    #1 {o.a, o.b} = 2'b11;
    #1 {o.a, o.b} = 2'b00;
    #1 {o.a, o.b} = 2'b11;
    #1 $display("%0d", count);
  end
endmodule
''', ['2']),
}


def run(program, path, tier):
    done = subprocess.run([program, f'--tier={tier}', str(path)], capture_output=True, text=True,
                          timeout=300, check=False)
    return done.returncode, done.stdout, done.stderr


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    designs = {}
    for target, assignment, place, control in itertools.product(TARGETS, ASSIGNMENTS, PLACES,
                                                                CONTROLS):
        # Every pair of the four axes is there without the whole product.
        index = (list(TARGETS).index(target) + 2 * list(ASSIGNMENTS).index(assignment) +
                 3 * list(PLACES).index(place) + list(CONTROLS).index(control))
        if place != 'initial' and index % 3 != 0:
            continue
        if target == 'stream' and assignment == 'blocking_delay':
            continue  # Not supported yet.
        text, count = design(target, assignment, place, control)
        designs[f'{target}-{assignment}-{place}-{control}'] = (text, [str(count)])
    for name, row in FIXED.items():
        designs[f'fixed-{name}'] = row
    failures = 0
    with tempfile.TemporaryDirectory() as scratch, ThreadPoolExecutor(args.jobs) as pool:
        waiting = []
        for name, (text, expected) in designs.items():
            path = Path(scratch) / f'{name}.sv'
            path.write_text(text)
            for tier in ('vm', 'native') if name.startswith(('fixed', 'concat')) else ('vm',):
                waiting.append((name, tier, expected, pool.submit(run, args.kirimasim, path, tier)))
        for name, tier, expected, job in waiting:
            code, out, error = job.result()
            if code != 0 or out.split('\n')[:-1] != expected:
                failures += 1
                print(f'{name} {tier}: exit {code}, {out.split()} for {expected}\n{error[:300]}')
        # The marks around the writes stay only where a condition reads two of them.
        for control, marks in ('@(s.a)', 0), ('@(s.a iff s.b)', 2):
            path = Path(scratch) / 'marks.sv'
            path.write_text('module top; struct {logic a, b;} s; initial s = \'{1, 1};\n'
                            f'always {control} $display("x"); endmodule\n')
            dump = subprocess.run([args.kirimasim, '--dump-sir', str(path)], capture_output=True,
                                  text=True, timeout=300, check=False).stdout
            if 'process' not in dump or dump.count('writes.') != marks:
                failures += 1
                print(f'marks with {control}: {dump.count("writes.")} for {marks}')
    print(f'{len(designs)} designs, {failures} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
