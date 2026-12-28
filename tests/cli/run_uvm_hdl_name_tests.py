#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The names that the HDL access functions of UVM find (CLI.md 2.3): members of
packed structures, elements, bits and part-selects (IEEE 1800-2023 11.5.1,
23.6), as place x type x name x access.

Each name is also an expression of the source, which says what the access has to
read and which bits it has to write."""

import argparse
import concurrent.futures
from pathlib import Path
import subprocess
import tempfile

TYPES = '''package shapes;
  typedef struct packed { logic [3:0] hi; logic [0:3] lo; } pair_t;
  typedef struct packed { pair_t [1:0] p; logic one; logic [2:0][3:0] m; bit [7:0] two; } deep_t;
  typedef union packed { pair_t p; logic [7:0] all; } both_t;
  typedef enum logic [2:0] { A, B, C } state_t;
  typedef struct packed { state_t s; logic [4:0] rest; } coded_t;
endpackage
'''
# The type of an object, its bits, and what is named in it.
SHAPES = {
    'structure': ('pair_t', 8, ['', '.hi', '.lo', '.hi[3]', '.lo[3]', '.hi[2:1]', '.lo[1:2]', '[7:4]', '[5]']),
    'nested': ('deep_t', 37, ['.p', '.p[1]', '.p[0].hi', '.p[1].lo[0:1]', '.p[1:0]', '.p[0:0]', '.one', '.m',
                              '.m[2]', '.m[2:1]', '.m[1][2:1]', '.two', '.two[6:3]', '[36:5]']),
    'union': ('both_t', 8, ['.p', '.p.hi', '.p.lo[2]', '.all', '.all[6:2]']),
    'enumeration': ('coded_t', 8, ['.s', '.rest', '.rest[3:1]', '.s[1:0]']),
    'down': ('logic [15:8]', 8, ['', '[15]', '[12:9]', '[8:8]', '[15:8]']),
    'up': ('logic [2:9]', 8, ['', '[2]', '[3:6]', '[2:9]']),
    'signed': ('logic signed [70:0]', 71, ['[70:60]', '[40:30]', '[64:0]']),
    'rows': ('logic [2:0][0:3]', 12, ['[2]', '[2:1]', '[1][1:2]', '[0:0]', '[2][3]']),
    'integer': ('int', 32, ['[31:28]', '[15:0]']),
}
# The names of every bit of an object, which are those of the whole.
WHOLE = {'structure': [''], 'union': ['.p', '.all'], 'down': ['', '[15:8]'], 'up': ['', '[2:9]']}
# Where the object is: its declaration, the name of it, and whether it is a net.
PLACES = {
    'variable': ('{t} v = {i};', 'v', False),
    'net': ('wire {t} v = {i};', 'v', True),
    'array': ('{t} v [2:3] = \'{{{i}, {i}}};', 'v[3]', False),
    'generate': ('for (genvar g = 0; g < 2; g++) begin : b {t} v = {i}; end', 'b[1].v', False),
    'block': ('initial begin : named static {t} v = {i}; end', 'named.v', False),
    'record': ('typedef struct {{ int n; {t} v; }} record_t; record_t r [1:0] = \'{{2{{\'{{7, {i}}}}}}};',
               'r[0].v', False),
    'package': ('{t} v = {i};', 'held::v', False),
}
# Names that the declaration does not have.
ABSENT = {
    'structure': ['.none', '.hi[4]', '.hi[1:2]', '.lo[2:1]', '.hi[4:3]', '.hi[3:', '.hi[a:b]', '.hi[:]', '.hi.lo'],
    'down': ['[9:12]', '[7:0]', '[16:15]', '[7]', '[12-:2]'],
    'up': ['[6:3]', '[1:4]'],
    'rows': ['[1:2]', '[3:1]', '[1][2:1]'],
}
DATA = 'logic [255:0]'
IMPORTS = f'''  import "DPI-C" context function int uvm_hdl_check_path(string path);
  import "DPI-C" context function int uvm_hdl_read(string path, output {DATA} value);
  import "DPI-C" context function int uvm_hdl_deposit(string path, {DATA} value);
  import "DPI-C" context function int uvm_hdl_force(string path, {DATA} value);
  import "DPI-C" context function int uvm_hdl_release(string path);
'''


def design(place, shape):
    """A design that checks every name of a shape at a place."""
    kind, width, names = SHAPES[shape]
    declaration, name, net = PLACES[place]
    start = f"{width}'({width + 3}'h5A3C96_17E2_4B8D % {width + 3}'d{(1 << width) - 5 if width < 60 else 987654321987})"
    if kind == 'int' and net:
        kind = 'integer'
    around = 'package held;', 'endpackage'
    if place != 'package':
        around = 'module leaf;', 'endmodule'
    lines = [TYPES, around[0], '  import shapes::*;',
             '  ' + declaration.format(t=kind, i=start), around[1],
             'module top;', '  import shapes::*;', IMPORTS + ('' if place == 'package' else '  leaf l[1:0]();'), f'  {DATA} got;',
             f'  {kind} want;', f'  logic [{width - 1}:0] old;', '  int checks, bad;',
             '  function automatic void expects(bit ok, string what);',
             '    checks++;', '    if (!ok) begin bad++; $display("bad: %s", what); end',
             '  endfunction', '  initial begin', '    #1;']
    whole = name if place == 'package' else f'l[1].{name}'
    prefix = '' if place == 'package' else 'top.'
    wholes = [part for part in names if part in WHOLE.get(shape, [])]
    for part in names:
        turned = f"state_t'(~want{part})" if part == '.s' else f'~want{part}'
        path = f'"{prefix}{whole}{part}"'
        lines += [f'    got = \'x; expects(uvm_hdl_check_path({path}) == 1, {{"path ", {path}}});',
                  f'    expects(uvm_hdl_read({path}, got) == 1, {{"read ", {path}}});',
                  f'    expects(got === 256\'({{{whole}{part}}}), {{"value ", {path}}});',
                  f'    old = {whole}; want = {whole}; want{part} = {turned};']
        write = 'force' if net else 'deposit'
        lines += [f'    expects(uvm_hdl_{write}({path}, 256\'({{want{part}}})) == 1, {{"{write} ", {path}}});',
                  f'    #1 expects({whole} === want, {{"after {write} ", {path}}});']
        if net:
            lines.append(f'    expects(uvm_hdl_release({path}) == 1, {{"release ", {path}}});')
            lines.append(f'    #1 expects({whole} === old, {{"after release ", {path}}});')
        elif part not in wholes:
            # 10.6.2: only a whole variable can be forced.
            lines += [f'    expects(uvm_hdl_force({path}, 0) == 0, {{"force ", {path}}});',
                      f'    #1 expects({whole} === want, {{"after force ", {path}}});']
        else:
            lines += [f'    want{part} = {turned};',
                      f'    expects(uvm_hdl_force({path}, 256\'(want)) == 1, {{"force ", {path}}});',
                      f'    #1 expects({whole} === want, {{"after force ", {path}}});',
                      f'    expects(uvm_hdl_release({path}) == 1, {{"release ", {path}}});']
    for part in ABSENT.get(shape, []):
        path = f'"{prefix}{whole}{part}"'
        lines.append(f'    expects(uvm_hdl_check_path({path}) == 0 && uvm_hdl_read({path}, got) == 0, {{"absent ", {path}}});')
    lines += ['    $display("%0d checks, %0d bad", checks, bad);', '  end', 'endmodule', '']
    count = len(names) * 7 + (0 if net else len(wholes)) + len(ABSENT.get(shape, []))
    return '\n'.join(lines), count


def run(exe, place, shape, tier):
    source, count = design(place, shape)
    with tempfile.TemporaryDirectory() as scratch:
        path = Path(scratch) / 'design.sv'
        path.write_text(source)
        result = subprocess.run([str(exe), '--uvm-dpi', f'--tier={tier}', '--top=top', str(path)],
                                cwd=scratch, capture_output=True, text=True, timeout=120)
    if result.returncode or result.stdout != f'{count} checks, 0 bad\n':
        errors = [line for line in result.stderr.splitlines() if 'error' in line]
        return (f'{place} {shape} {tier}: code {result.returncode}, wanted {count} checks\n'
                + '\n'.join(result.stdout.splitlines()[:12] + errors[:4]))
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--only', default='')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    cases = [(place, shape, 'vm') for place in PLACES for shape in SHAPES]
    cases += [('variable', 'nested', 'native'), ('net', 'nested', 'native')]
    cases = [case for case in cases if args.only in ' '.join(case)]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        failures = [text for text in pool.map(lambda case: run(exe, *case), cases) if text]
    print('\n'.join(failures))
    print(f'{len(cases) - len(failures)} of {len(cases)} designs passed')
    return 1 if failures or not cases else 0


if __name__ == '__main__':
    raise SystemExit(main())
