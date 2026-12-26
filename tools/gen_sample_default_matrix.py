#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the tests of default arguments of a covergroup's sample method
(IEEE 1800-2023 13.5.3, 19.8.1).

  tools/gen_sample_default_matrix.py           # writes the files
  tools/gen_sample_default_matrix.py --check   # exit 1 if a file differs

The names in a default are looked up where the covergroup is declared, and the
default is evaluated at each call that leaves its argument out. The axes: the
container of the covergroup (a file each), what the default is, and the form of
the call. Each covergroup has one bin for each value from 0 to 9, and a design
prints the bins that the calls have hit.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / 'tests/suite/proc'

# The defaults that need no more than the package, and those of the container.
COMMON = {
    'literal': ('3', 3, 3),
    'package_parameter': ('pack::four', 4, 4),
    'package_function': ('pack::twice(1)', 2, 2),
    'package_variable': ('pack::moving', 1, 5),
    'expression': ('pack::twice(pack::moving) - 1', 1, 9),
}
# The container: what it declares, the defaults that use it, and its items.
LOCAL = """  localparam int own = 6;
  int here = 7;
  function automatic int next(int by);
    return here + by;
  endfunction
"""
OWN = {'parameter': ('own', 6, 6), 'variable': ('here', 7, 8), 'function': ('next(1)', 8, 9)}
STATIC = {'static_property': ('shared', 7, 8), 'static_method': ('next(1)', 8, 9)}
CONTAINERS = {
    'module': ('module top;\n' + LOCAL, OWN, 'endmodule\n', 'top'),
    'generate': ('module top;\n  if (1) begin : g\n' + LOCAL, OWN, '  end\nendmodule\n', 'top.g'),
    'interface': ('interface plug;\n' + LOCAL, OWN, 'endinterface\nmodule top;\n  plug i();\nendmodule\n', ''),
    'program': ('program runner;\n' + LOCAL, OWN, 'endprogram\nmodule top;\n  runner r();\nendmodule\n', ''),
    'package': ('package held;\n' + LOCAL, OWN, None, ''),
    'class': ('class holder;\n  localparam int own = 6;\n  int here = 7;\n  static int shared = 7;\n'
              '  static function int next(int by);\n    return shared + by;\n  endfunction\n',
              {'parameter': ('own', 6, 6), 'property': ('here', 7, 8), **STATIC}, None, ''),
}


def files():
    for container, (start, own, end, _) in CONTAINERS.items():
        test = f'sample_default_{container}'
        defaults = {**COMMON, **own}
        names, groups, calls, expected = [], [], [], []
        embedded = container == 'class'
        for name, (value, first, second) in defaults.items():
            groups.append(f"""  covergroup {name}_t with function sample(int a = {value}, int b = 0);
    seen: coverpoint a {{ bins at[] = {{[0:9]}}; }}
    other: coverpoint b {{ bins at[] = {{[0:9]}}; }}
  endgroup
""")
            names.append(name)
        handle = (lambda n: f'{n}_t') if embedded else (lambda n: f'{n}_g')
        news = '' if embedded else ''.join(f'  {n}_t {n}_g = new;\n' for n in names)
        moves = ['pack::moving = 5;'] + (['here = 8;'] if 'here' in start else []) + \
                (['shared = 8;'] if embedded else [])
        # After the first call one value of ten, after the second two if it moved.
        for call in ('()', '(, 4)', '(.b(5))'):
            calls += [f'    {handle(n)}.sample{call};' for n in names]
            calls += [f'    pack::show("{n}", {handle(n)}.seen.get_inst_coverage(), '
                      f'{handle(n)}.other.get_inst_coverage());' for n in names]
            if call == '()':
                calls += ['    ' + m for m in moves]
            turn = ('()', '(, 4)', '(.b(5))').index(call)
            for name, (_, first, second) in defaults.items():
                hit = {first} if turn == 0 else {first, second}
                expected.append(f'{name} {10 * len(hit)} {10 * (turn + 1)}')
        body = '\n'.join(calls)
        inside = start + ''.join(groups) + news
        if embedded:
            made = '\n'.join(f'    {n}_t = new;' for n in names)
            inside += f'  function new();\n{made}\n  endfunction\n  function void run();\n{body}\n  endfunction\n'
            text = inside + 'endclass\nmodule top;\n  holder h = new;\n  initial h.run();\nendmodule\n'
        elif container == 'package':
            text = inside + f'  function automatic void run();\n{body}\n  endfunction\nendpackage\n' \
                            'module top;\n  initial held::run();\nendmodule\n'
        else:
            text = inside + f'  initial begin\n{body}\n  end\n' + end
        yield test + '.sv', header(test, 'The defaults of a sample method are those of its declaration') + \
            """package pack;
  parameter int four = 4;
  int moving = 1;
  function automatic int twice(int x);
    return 2 * x;
  endfunction
  function automatic void show(string name, real a, real b);
    $display("%s %0.0f %0.0f", name, a, b);
  endfunction
endpackage
""" + text
        yield test + '.expected', '\n'.join(expected) + '\n'


def header(test, description):
    return f'''/*
:name: {test}
:description: {description}
:tags: covergroup
:type: simulation
:lrm: 1800-2023 13.5.3 19.8.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:issue: 408
:generator: gen_sample_default_matrix.py@1
:top_module: top
:expected_stdout: @{test}.expected
*/
// Generated by tools/gen_sample_default_matrix.py; edit the generator.
`timescale 1ns/1ns
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    made = dict(files())
    wrong = [n for n, text in made.items()
             if not (OUT / n).exists() or (OUT / n).read_text() != text]
    if args.check:
        for name in wrong:
            print(f'out of date: tests/suite/proc/{name}')
        return 1 if wrong else 0
    for name in wrong:
        (OUT / name).write_text(made[name])
    print(f'sample default matrix: {len(made) // 2} tests')
    return 0


if __name__ == '__main__':
    sys.exit(main())
