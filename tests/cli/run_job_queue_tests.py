#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The stochastic queues: $q_initialize and its like (IEEE 1800-2023 20.15).

A model of the queues, written here from the clause and SYSTEM_TASKS.md 17,
gives the expected text. Random series of calls run over the queue types, the
places of the calls, the kinds of variables that take the results and the
time units.
"""
import argparse
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from fractions import Fraction
from pathlib import Path

OK, FULL, UNDEFINED, EMPTY, BAD_TYPE, BAD_LENGTH, DUPLICATE = range(7)
X = None


class Queues:
    """The queues of Table 20-9 and the numbers of Tables 20-10 and 20-11."""

    def __init__(self, unit):
        self.rows, self.unit = {}, unit

    def create(self, name, kind, length):
        if name is X:
            return UNDEFINED
        if kind not in (1, 2):
            return BAD_TYPE
        if length is X or length <= 0:
            return BAD_LENGTH
        if name in self.rows:
            return DUPLICATE
        self.rows[name] = {'last': kind == 2, 'most': length, 'jobs': [], 'longest': 0,
                           'came': [], 'waits': []}
        return OK

    def add(self, name, job, inform, now):
        row = self.rows.get(name)
        if row is None:
            return UNDEFINED
        if len(row['jobs']) == row['most']:
            return FULL
        row['jobs'].append((job, inform, now))
        row['came'].append(now)
        row['longest'] = max(row['longest'], len(row['jobs']))
        return OK

    def remove(self, name, now):
        row = self.rows.get(name)
        if row is None:
            return X, X, UNDEFINED
        if not row['jobs']:
            return X, X, EMPTY
        job, inform, came = row['jobs'].pop(-1 if row['last'] else 0)
        row['waits'].append(now - came)
        return job, inform, OK

    def full(self, name):
        row = self.rows.get(name)
        if row is None:
            return 0, UNDEFINED
        return int(len(row['jobs']) == row['most']), OK

    def exam(self, name, code, now):
        row = self.rows.get(name)
        if row is None:
            return X, UNDEFINED
        came, waiting = row['came'], [now - job[2] for job in row['jobs']]
        times = {2: [b - a for a, b in zip(came, came[1:])],
                 4: [min(row['waits'])] if row['waits'] else [],
                 5: [max(waiting)] if waiting else [],
                 6: row['waits'] + waiting}
        if code == 1:
            return len(row['jobs']), OK
        if code == 3:
            return row['longest'], OK
        if not times.get(code):
            return X, OK
        mean = Fraction(sum(times[code]), len(times[code]) * self.unit)
        return int(mean + Fraction(1, 2)), OK


# How each place wraps the statements. The calls name the queues of the one
# simulation wherever they are.
PLACES = {
    'initial': '{decls}\n  initial begin\n{body}\n  end',
    'automatic': '  task automatic run();\n{decls}\n{body}\n  endtask\n  initial run();',
    'class': '  class c;\n{decls}\n  task run();\n{body}\n  endtask\n  endclass\n'
             '  initial begin c o; o = new; o.run(); end',
    'fork': '{decls}\n  initial fork begin\n{body}\n  end join',
    'package': None,
}
# Declarations of three variables, their names, and how each is shown. The
# numbers fit in all of them; those that cannot hold x show it as 0.
TARGETS = {
    'integer': ('integer a, b, s;', ('a', 'b', 's'), True),
    'int': ('int a, b, s;', ('a', 'b', 's'), False),
    'narrow': ('logic [15:0] a, b; bit [3:0] s;', ('a', 'b', 's'), True),
    'member': ('struct { logic [31:0] a; struct { logic [31:0] b; } in; } r; integer s;',
               ('r.a', 'r.in.b', 's'), True),
    'packed': ('struct packed { logic [31:0] a, b; logic [7:0] s; } r;', ('r.a', 'r.b', 'r.s'),
               True),
    'element': ('integer m[3]; int i = 1;', ('m[i - 1]', 'm[i]', 'm[i + 1]'), True),
    'associative': ('integer m[string];', ('m["a"]', 'm["b"]', 'm["s"]'), True),
    'queue': ("integer m[$] = '{0, 0, 0};", ('m[0]', 'm[1]', 'm[$]'), True),
    'concatenation': ('logic [15:0] a1, a0, b1, b0; integer s;', ('{a1, a0}', '{b1, b0}', 's'),
                      True),
}


def literal(value):
    return "32'bx" if value is X else str(value)


def shown(value, four):
    return ('x' if four else '0') if value is X else str(value)


def series(seed, place, target, unit, precision, steps=60):
    """A design with a random series of calls, and the lines it prints."""
    draw = random.Random(seed)
    ratio = {'1ps': 1, '1ns': 10**3, '100ns': 10**5, '1us': 10**6}
    declare, (a, b, s), four = TARGETS[target]
    queues, now, lines, body = Queues(ratio[unit] // ratio[precision]), 0, [], []
    show = f'$display("%0d %0d %0d", {a}, {b}, {s});'
    names = [1, 2, -3, X]

    def expect(first, second, status):
        lines.append(f'{shown(first, four)} {shown(second, four)} {status}')

    for _ in range(steps):
        name = draw.choice(names[:3]) if draw.random() < 0.95 else X
        pick = draw.random()
        clear = f'{a} = 0; {b} = 0;'
        if pick < 0.12 or len(lines) < 4:
            kind = draw.choice([1, 2]) if draw.random() < 0.85 else draw.choice([0, 3, X])
            length = draw.randint(1, 5) if draw.random() < 0.85 else draw.choice([0, -2, X])
            body.append(f'{clear} $q_initialize({literal(name)}, {literal(kind)}, '
                        f'{literal(length)}, {s}); {show}')
            expect(0, 0, queues.create(name, kind, length))
        elif pick < 0.42:
            job, inform = draw.randint(0, 9999), draw.choice([draw.randint(0, 9999), X])
            body.append(f'{clear} $q_add({literal(name)}, {job}, {literal(inform)}, {s}); {show}')
            expect(0, 0, queues.add(name, job, inform, now))
        elif pick < 0.6:
            body.append(f'$q_remove({literal(name)}, {a}, {b}, {s}); {show}')
            expect(*queues.remove(name, now))
        elif pick < 0.7:
            body.append(f'{b} = 0; {a} = $q_full({literal(name)}, {s}); {show}')
            full, status = queues.full(name)
            expect(full, 0, status)
        else:
            code = draw.randint(1, 6) if draw.random() < 0.95 else draw.choice([0, 7, X])
            body.append(f'{b} = 0; $q_exam({literal(name)}, {literal(code)}, {a}, {s}); {show}')
            value, status = queues.exam(name, code, now)
            expect(value, 0, status)
        if draw.random() < 0.6:
            # In the global precision, whatever the unit is.
            ticks = draw.randint(1, 40)
            body.append(f'#{ticks * int(precision[:-2])}{precision[-2:]};')
            now += ticks
    text = '\n'.join('    ' + line for line in body)
    decls = '\n'.join('    ' + line for line in [declare])
    head = f'`timescale {unit}/{precision}\n'
    if place == 'package':
        source = (f'{head}package p;\n  task automatic run();\n{decls}\n{text}\n  endtask\n'
                  'endpackage\nmodule top;\n  initial p::run();\nendmodule\n')
    else:
        source = f'{head}module top;\n{PLACES[place].format(decls=decls, body=text)}\nendmodule\n'
    return source, lines


# What a series does not show: the indices are taken before the call, the
# queues are one set for the design, a function's status in an expression, and
# the time unit of each caller.
FIXED = {
    'indices': ('''
module top;
  integer m[4], s; int i;
  function automatic int next(); return i++; endfunction
  initial begin
    $q_initialize(1, 1, 2, s);
    $q_add(1, 5, 6, s);
    m = '{4{0}};
    $q_remove(1, m[next()], m[next()], m[next()]);
    $display("%0d %0d %0d %0d %0d", i, m[0], m[1], m[2], m[3]);
    i = 1; m = '{7, 1, 2, 3};
    $q_add(m[i], 8, 9, i);
    $q_remove(1, i, m[i], s);
    $display("%0d %0d %0d %0d", i, m[0], m[1], s);
  end
endmodule
''', ['3 5 6 0 0', '8 9 1 0']),
    'units': ('''
`timescale 1ns/1ps
module late(input integer q);
  integer v, s;
  task exam(input integer code); $q_exam(q, code, v, s); endtask
endmodule
`timescale 1us/1ns
module slow;
  integer v, s;
  task exam(input integer q, code); $q_exam(q, code, v, s); endtask
endmodule
`timescale 1ns/1ps
module top;
  integer s; int full; logic f;
  late a(1); slow b();
  initial begin
    $q_initialize(1, 1, 1, s);
    $q_add(1, 0, 0, s);
    #1500.4;
    a.exam(5); b.exam(1, 5);
    $display("%0d %0d", a.v, b.v);
    if ($q_full(1, s) && s == 0) $display("full");
    f = $q_full(7, s) | (s == 2);
    $display("%b", f);
    void'($q_full(9, s));
    $display("%0d", s);
  end
endmodule
''', ['1500 2', 'full', '1', '2']),
    # One variable for several outputs takes them from left to right.
    'one-variable': ('''
module top;
  integer v, s;
  initial begin
    $q_initialize(1, 1, 2, s);
    $q_add(1, 5, 6, s);
    $q_add(1, 7, 8, s);
    $q_remove(1, v, v, s);
    $display("%0d %0d", v, s);
    $q_remove(1, v, v, v);
    $display("%0d", v);
  end
endmodule
''', ['6 0', '0']),
    'unknown-code': ('''
module top;
  integer v = 0, s;
  initial begin
    $q_initialize(1, 1, 2, s);
    $q_exam(1, 7, v, s);
    $display("%0d %0d", v, s);
  end
endmodule
''', ['x 0']),
}
WARNING = 'no statistic has this code'


def run(program, path, tier):
    done = subprocess.run([program, f'--tier={tier}', str(path)], capture_output=True, text=True,
                          timeout=300, check=False)
    return done.returncode, done.stdout, done.stderr


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    designs = {f'fixed-{name}': row for name, row in FIXED.items()}
    units = [('1ns', '1ps'), ('1ns', '1ns'), ('1us', '100ns'), ('100ns', '1ps')]
    for i, target in enumerate(TARGETS):
        for j, place in enumerate(PLACES):
            unit = units[(i + j) % len(units)]
            designs[f'{target}-{place}-{unit[0]}-{unit[1]}'] = series(f'{target}-{place}', place,
                                                                     target, *unit)
    failures = 0
    with tempfile.TemporaryDirectory() as scratch, ThreadPoolExecutor(args.jobs) as pool:
        waiting = []
        for name, (text, expected) in designs.items():
            path = Path(scratch) / f'{name}.sv'
            path.write_text(text)
            for tier in ('vm', 'native') if 'fixed' in name or 'initial' in name else ('vm',):
                waiting.append((name, tier, expected, pool.submit(run, args.kirimasim, path, tier)))
        for name, tier, expected, job in waiting:
            code, out, error = job.result()
            got = out.split('\n')[:-1]
            if name.startswith('fixed') and (WARNING in error) != (name == 'fixed-unknown-code'):
                failures += 1
                print(f'{name} {tier}: the warning about the code: {error[:300]}')
            if code != 0 or got != expected:
                failures += 1
                at = next((i for i, pair in enumerate(zip(got, expected)) if pair[0] != pair[1]),
                          min(len(got), len(expected)))
                print(f'{name} {tier}: exit {code}, line {at + 1}: {got[at:at + 1]} for '
                      f'{expected[at:at + 1]}\n{error[:300]}')
    print(f'{len(designs)} designs, {failures} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
