#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Constant arrays that an index of the run reads, in designs that C code can
look into (IEEE 1800-2023 6.20, 37.28): place x type. The array has storage
then, which is no variable that VPI finds: a name of it is not found, whichever
index the source uses, and no write reaches the constant."""

import argparse
import concurrent.futures
from pathlib import Path
import subprocess
import tempfile

IMPORTS = '''  import "DPI-C" context function int uvm_hdl_check_path(string path);
  import "DPI-C" context function int uvm_hdl_deposit(string path, logic [255:0] value);
  import "DPI-C" context function int uvm_hdl_force(string path, logic [255:0] value);
'''
# A type of the elements, the dimensions, the value and what reads one element.
TYPES = {
    'integer': ('int', '[2]', "'{11, 12}", '{n}[{i}]'),
    'rows': ('bit [6:0]', '[2][1:0]',  # The second dimension goes down.
             "'{'{1, 2}, '{3, 4}}", '{n}[{i}][{i}]'),
    'string': ('string', '[0:1]', '\'{"no", "yes"}', '{n}[{i}]'),
    'real': ('real', '[1:0]', "'{0.5, 1.5}", '{n}[{i}]'),
    'structure': ('pair_t', '[2]', "'{'{1, 2}, '{3, 4}}", '{n}[{i}].b'),
    'enumeration': ('color_t', '[2]', "'{red, green}", '{n}[{i}]'),
}
UNIT = '''package shapes;
  typedef struct { int a; byte b; } pair_t;
  typedef enum { red, green } color_t;
endpackage
import shapes::*;
'''
METHOD = '''    int x = 1;
    function void show(int turn);
      if ({one} == {same}) $display("%0d %p", turn, {one});
      else $display("bad %p %p", {one}, {same});
    endfunction
'''
CLASS = '''  class holder;
    localparam {t} LIST{d} = {v};
{m}  endclass
'''
# Where the array is: the text before the module, in it, what shows an element,
# and the name of the array, where the design has one.
PLACES = {
    'module': ('', '  localparam {t} LIST{d} = {v};\n  int x = 1;\n', None, 'top.LIST'),
    'parameter': ('', '  parameter {t} LIST{d} = {v};\n  int x = 1;\n', None, 'top.LIST'),
    'package': ('package held;\n  import shapes::*;\n  localparam {t} LIST{d} = {v};\nendpackage\n',
                '  import held::*;\n  int x = 1;\n', None, 'held::LIST'),
    'unit': ('localparam {t} LIST{d} = {v};\n', '  int x = 1;\n', None, None),
    'interface': ('interface bus;\n  localparam {t} LIST{d} = {v};\n{m}endinterface\n', '  bus i();\n',
                  'i.show({k});', 'top.i.LIST'),
    'package class': ('package held;\n  import shapes::*;\n{c}endpackage\n', '  held::holder o = new;\n',
                      'o.show({k});', None),
    'module class': ('', '{c}  holder o = new;\n', 'o.show({k});', None),
    'unit class': ('{c}', '  holder o = new;\n', 'o.show({k});', None),
    'base class': ('class base;\n  localparam {t} LIST{d} = {v};\nendclass\nclass holder extends base;\n{m}endclass\n',
                   '  holder o = new;\n', 'o.show({k});', None),
    'specializations': ('class holder #(int N = 0);\n  localparam {t} LIST{d} = {v};\n{m}endclass\n',
                        '  holder #(1) o = new;\n  holder #(2) p = new;\n', 'o.show({k}); p.show({k});', None),
    'static method': ('class holder;\n  localparam {t} LIST{d} = {v};\n{m}endclass\n'.replace('{m}', '{s}'),
                      '', 'holder::show({k});', None),
}


def design(place, kind):
    of, dims, value, read = TYPES[kind]
    before, inside, call, name = PLACES[place]
    one, same = read.format(n='LIST', i='x'), read.format(n='LIST', i='1')
    method = METHOD.format(one=one, same=same)
    static = method.replace('    int x', '    static int x').replace('    function', '    static function')
    fill = {'t': of, 'd': dims, 'v': value, 'm': method, 's': static,
            'c': CLASS.format(t=of, d=dims, v=value, m=method)}
    if call is None:
        call = f'if ({one} == {same}) $display("%0d %p", {{k}}, {one});'
    names = []
    if name:
        element = read.format(n=name, i='1')
        names = [f'uvm_hdl_{f}("{path}"{more})' for path in (name + '[1]', element)
                 for f, more in (('check_path', ''), ('deposit', ', 0'), ('force', ', 0'))]
    lines = [UNIT, before.format(**fill), 'module top;', IMPORTS, inside.format(**fill), '  initial begin',
             '    ' + call.format(k=1)]
    for access in names:
        text = access.replace('"', "'")
        lines.append(f'    if ({access} != 0) $display("%s", "{text}");')
    lines += ['    #1 ' + call.format(k=2), '  end', 'endmodule', '']
    shown = {'integer': '12', 'rows': '3', 'string': '"yes"', 'real': '0.5', 'structure': '4',
             'enumeration': 'green'}[kind]
    times = 2 if place == 'specializations' else 1
    return '\n'.join(lines), ''.join(f'{turn} {shown}\n' * times for turn in (1, 2))


def run(exe, place, kind, tier):
    source, wanted = design(place, kind)
    with tempfile.TemporaryDirectory() as scratch:
        path = Path(scratch) / 'design.sv'
        path.write_text(source)
        result = subprocess.run([str(exe), '--uvm-dpi', f'--tier={tier}', '--top=top', str(path)],
                                cwd=scratch, capture_output=True, text=True, timeout=120)
    if result.returncode or result.stdout != wanted:
        errors = [line for line in result.stderr.splitlines() if 'error' in line]
        return f'{place}, {kind}, {tier}: code {result.returncode}\n' + '\n'.join(
            result.stdout.splitlines()[:8] + errors[:4])
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--only', default='')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    cases = [(place, kind, 'vm') for place in PLACES for kind in TYPES]
    cases += [('module', 'integer', 'native'), ('package class', 'integer', 'native')]
    cases = [case for case in cases if args.only in ', '.join(case)]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        failures = [text for text in pool.map(lambda case: run(exe, *case), cases) if text]
    print('\n'.join(failures))
    print(f'{len(cases)} designs, {len(failures)} failed')
    return 1 if failures or not cases else 0


if __name__ == '__main__':
    raise SystemExit(main())
