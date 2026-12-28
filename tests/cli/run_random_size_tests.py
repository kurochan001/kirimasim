#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Sizes of random arrays that the elements of other arrays constrain
(IEEE 1800-2023 18.4, 18.5.7.1).

The script crosses the array that the constraint reads (its kind, and where it
is declared) with the form of the constraint, with the random array whose size
it is and with who randomizes. Each design asks ordinary expressions which
sizes fit, and compares them with those that many calls give."""

import argparse
import itertools
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CALLS = 250  # 8 sizes miss one in 1 of a million million runs of these.

# The kinds of arrays: a declaration with {} for the name, its value, and the
# expression that a size is compared with. k is 1.
KINDS = {
    'fixed': ('int {}[4]', "'{3, 5, 2, 6}", '{}[1]'),
    'index': ('byte {}[4:1]', "'{3, 5, 2, 6}", '{}[k + 1]'),
    'dimensions': ('bit [3:0] {}[2][2]', "'{'{1, 2}, '{7, 4}}", '{}[1][k]'),
    'queue': ('int {}[$]', "'{4, 6, 5}", '{}[k]'),
    'dynamic': ('shortint {}[]', "'{4, 0}", '{}[0]'),
    'integer keys': ('bit [7:0] {}[int]', "'{-4: 1, 9: 5}", '{}[8 + k]'),
    'string keys': ('int {}[string]', "'{\"b\": 2, \"a\": 6}", '{}["b"]'),
    'nested': ('int {}[$][$]', "'{'{1, 6}, '{2, 4}}", '{}[k][1]'),
    'structures': ('row {}[2]', "'{'{1, 6}, '{2, 4}}", '{}[k].length'),
    'states': ('logic [2:0] {}[3]', "'{3, 2, 5}", '{}[2]'),
    'part': ('bit [3:0] {}[2]', "'{4'b0110, 4'b1011}", '{}[1][2:1]'),
    'two elements': ('int {}[3]', "'{1, 2, 3}", '({0}[0] + {0}[2])'),
    'sum': ('int {}[3]', "'{1, 2, 3}", '{}.sum()'),
    'not random now': ('rand int {}[3]', "'{1, 2, 3}", '{}[k]'),
    'random index': ('int {}[4]', "'{3, 5, 2, 6}", '{}[pick]'),
    'random index of a queue': ('int {}[$]', "'{3, 5, 2}", '{}[pick]'),
}
PLACES = ('constant', 'module', 'property', 'static', 'object', 'argument', 'local')
# The forms: the constraint, and the same as an expression. {0} is the size,
# {1} the element and {2} the array.
FORMS = {
    'equal': ('{0} == {1};', '{0} == {1}'),
    'other way': ('{1} == {0};', '{0} == {1}'),
    'below': ('{0} < {1};', '{0} < {1}'),
    'not': ('!({0} >= {1});', '{0} < {1}'),
    'guard': ('k == 1 -> {0} == {1};', '{0} == {1}'),
    'guard of the element': ('{1} > 2 -> {0} == 1;', '{1} <= 2 || {0} == 1'),
    'other branch': ('if (k == 0) {0} == 1; else {0} == {1};', '{0} == {1}'),
    'inside': ('{0} inside {{0, [{1}:6]}};', '{0} inside {{0, [{1}:6]}}'),
    'array': ('{0} inside {{{2}}};', '{0} inside {{{2}}}'),
    'dist': ('{0} dist {{{1} := 1, 1 := 2}};', '{0} inside {{{1}, 1}}'),
    'soft': ('soft {0} == {1};', '{0} == {1}'),
    'soft beside': ('soft {0} == {1}; {0} == 1;', '{0} == 1'),
    'loop': ('foreach ({2}[i]) {0} != {2}[i];', '!({0} inside {{{2}}})'),
    'and its elements': ('{0} == {1}; foreach ({3}[e]) {3}[e] == e + {1};', '{0} == {1}'),
}
# The random array: what the class declares, what stands around a constraint
# of its size, and how the function names the array.
SIZED = {
    'dynamic': ('rand int p[];', '{}', 'p', 'o.p'),
    'queue': ('rand bit [7:0] p[$];', '{}', 'p', 'o.p'),
    'of handles': ('rand cell_ p[]; ', '{}', 'p', 'o.p'),
    'of an element': ('rand holding u[2];', 'foreach (u[j]) {{ {} }}', 'u[j].p', 'o.u[1].p'),
    'of an object': ('rand holding u;', '{}', 'u.p', 'o.u.p'),
}


def program(kind, place, form, sized, caller):
    """The design of a case, or nothing for one that the language or the
    specification leaves out."""
    declared, value, element = KINDS[kind]
    constraint, holds = FORMS[form]
    declares, around, own, theirs = SIZED[sized]
    if caller == 'block' and place in ('argument', 'local'):
        return None
    if kind.endswith('keys') and place != 'property':
        return None  # Only of the randomized object (RANDOMIZE_SPEC.md).
    if kind == 'not random now' and place != 'property':
        return None
    if place == 'constant' and kind == 'nested':
        return None  # A constant of this type has no index that a run gives.
    if '{2}' in constraint and kind in ('structures', 'part', 'dimensions', 'nested',
                                        'string keys', 'integer keys'):
        return None
    if '{3}' in constraint and (sized != 'dynamic' or kind.startswith('random')):
        return None
    name = 'g.list' if place == 'object' else 'list'
    outside = 'o.' + name if place in ('property', 'static', 'object') else name
    inner = constraint.format(own + '.size()', element.format(name), name, own)
    text = around.format(f'{own}.size() < 8; {inner}')
    given = f'{declared.format("list")} = {value};'
    lines = ['typedef struct {int other; int length;} row;', 'module top;',
             '  class cell_; rand bit x; endclass',
             '  class holding; rand int p[$]; endclass']
    if place == 'constant':
        lines.append(f'  localparam {given}')
    if place == 'module':
        lines.append(f'  {given}')
    if place == 'object':
        lines.append(f'  class config_; {given} endclass')
    lines.append(f'  class holder;\n    {declares} rand bit [1:0] pick; int k = 1;')
    if place in ('property', 'static'):
        lines.append(f'    {"static " if place == "static" else ""}{given}')
    if place == 'object':
        lines.append('    config_ g = new;')
    if caller == 'block':
        lines.append(f'    constraint c {{ {text} }}')
    lines.append('    function new();')
    if kind == 'not random now':
        lines.append('      list.rand_mode(0);')
    if sized == 'of an element':
        lines.append('      foreach (u[j]) u[j] = new;')
    if sized == 'of an object':
        lines.append('      u = new;')
    lines += ['    endfunction', '  endclass']
    array = declared.format('list')
    formal = array if place == 'argument' else 'int unused'
    lines.append(f'  function automatic void check(holder o, input {formal});')
    if place == 'local':
        lines.append(f'    {given}')
    call = 'o.randomize()' if caller == 'block' else f'o.randomize() with {{ {text} }}'
    condition = holds.format('n', 'other', outside)
    if 'queue' in kind and 'pick' in element:
        condition = f'pick < 3 && ({condition})'
    lines += ['    bit expected[int], seen[int]; int wrong = 0; int k = 1;',
              '    for (int n = 0; n < 8; n++) for (int pick = 0; pick < 4; pick++)',
              f'      begin int other = {element.format(outside)}; if ({condition}) expected[n] = 1; end',
              f'    repeat ({CALLS}) begin',
              f'      if ({call}) seen[{theirs}.size()] = 1; else wrong++;', '    end',
              '    if (wrong != 0 || expected != seen) $display("%0d wrong, %p, not %p", wrong, seen,',
              '                                               expected);',
              '    $display("%0d sizes", expected.size());', '  endfunction',
              '  holder o = new;']
    if place == 'argument':
        lines.append(f'  {declared.format("given")} = {value};')
    lines += [f'  initial check(o, {"given" if place == "argument" else 0});', 'endmodule', '']
    return '\n'.join(line for line in lines if line)


# A size decides whether the soft items below stay (18.5.13.2).
FIXED = {'disable soft': """
module top;
  class holder;
    rand int p[$]; int lens[2] = '{1, 4}; rand bit k; rand bit [3:0] x;
    constraint low { soft x == 3; }
    constraint size { p.size() == lens[k]; }
    constraint high { if (p.size() == 4) disable soft x; }
  endclass
  holder o = new;
  initial begin
    automatic int kept = 0, dropped = 0, both[int];
    repeat (400) begin
      if (!o.randomize()) $display("no choice");
      both[o.p.size()] = 1;
      if (o.p.size() == 1) kept += o.x != 3; else dropped += o.x != 3;
    end
    if (kept != 0 || dropped < 100) $display("%0d %0d", kept, dropped);
    $display("%0d sizes", both.size());
  end
endmodule
""", 'a random array that nothing sizes': """
module top;
  class part; rand bit [3:0] q[]; endclass
  class holder;
    rand part u[]; int lens[$] = '{2, 5, 3};
    constraint c { foreach (u[i]) u[i].q.size() == lens[i]; }
    function new(); u = new[3]; foreach (u[i]) u[i] = new; endfunction
  endclass
  holder o = new;
  initial begin
    if (!o.randomize()) $display("no choice");
    if (o.u[0].q.size() == 2 && o.u[1].q.size() == 5 && o.u[2].q.size() == 3)
      $display("3 sizes");
  end
endmodule
""", 'sizes that only constraints of elements name': """
module top;
  class holder;
    rand byte unsigned a[], e[]; rand bit b[$:3], d[$:3];
    constraint sized { a.size() == 2; foreach (a[i]) a[i] >= b.size(); }
    constraint given { foreach (e[i]) e[i] >= d.size(); }
    function new(); e = new[2]; endfunction
  endclass
  holder o = new;
  initial begin
    automatic int wrong = 0, seen[int], other[int];
    repeat (250) begin
      if (!o.randomize()) wrong++;
      foreach (o.a[i]) if (o.a[i] < o.b.size()) wrong++;
      foreach (o.e[i]) if (o.e[i] < o.d.size()) wrong++;
      seen[o.b.size()] = 1;
      other[o.d.size()] = 1;
    end
    if (wrong != 0 || seen.size() != 5 || other != seen)
      $display("%0d wrong, %p, %p", wrong, seen, other);
    $display("%0d sizes", seen.size());
  end
endmodule
"""}


def judge(args, case):
    name, text = case
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 't.sv').write_text(text, encoding='utf-8')
        outputs = []
        for tier in ('vm', 'native'):
            done = subprocess.run([args.kirimasim, f'--tier={tier}', 't.sv'], cwd=folder,
                                  capture_output=True, text=True, check=False, timeout=240)
            lines = done.stdout.splitlines()
            if done.returncode or len(lines) != 1 or not lines[0].endswith(' sizes'):
                return f'{name} --tier={tier}: exit code {done.returncode}, {lines[:1]} ' \
                       f'{done.stderr[:400]}\n{text}'
            outputs.append(done.stdout)
        if len({*outputs}) != 1:
            return f'{name}: the tiers differ\n{text}'
    return ''


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--every', type=int, default=11, help='run one of so many of the cases')
    parser.add_argument('--first', type=int, default=0, help='from this one on')
    parser.add_argument('--only', default='', help='the cases whose name has this text')
    parser.add_argument('--show', action='store_true', help='print the designs and stop')
    args = parser.parse_args()
    args.kirimasim = str(Path(args.kirimasim).resolve())
    cases = []
    for number, key in enumerate(itertools.product(KINDS, PLACES, FORMS, SIZED,
                                                   ('block', 'inline'))):
        # A number that shares no factor with the lengths of the axes: every
        # pair of their values comes again and again.
        if number % args.every != args.first:
            continue
        text = program(*key)
        if text:
            cases.append((' / '.join(key), text))
    cases = [c for c in [*cases, *FIXED.items()] if args.only in c[0]]
    if args.show:
        for name, text in cases:
            print(f'// {name}\n{text}')
        return 0
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda c: judge(args, c), cases) if f]
    for failure in failures:
        print(failure)
    print(f'{len(cases)} cases, {len(failures)} failed')
    return int(bool(failures) or not cases)


if __name__ == '__main__':
    sys.exit(main())
