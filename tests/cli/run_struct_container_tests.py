#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Dynamic arrays, queues and associative arrays of unpacked structures, whose
values come together from several places (IEEE 1800-2023 7.5, 7.6, 7.9, 7.10,
10.10; SIR_SPEC.md 4.2).

A design has containers and fixed-size arrays of one structure, made from a
fixed seed. Its statements assign them to each other, join elements, whole
containers, slices of every kind and entries of an associative array into
them, pass such values to arguments, and change single elements between. The
elements that each container has after each step are worked out here.

axes: members with and without initial values x form of value x target x
place x argument"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import random
import subprocess
import sys
import tempfile
from pathlib import Path

# Name: declaration, the values of a new element, how a member is written
# from a number, and how the members are shown.
TYPES = {
    'plain': ('typedef struct { int a; logic [3:0] b; } T;', (0, None),
              lambda n: (n, n % 16), "'{{{0}, 4'd{1}}}", '%0d/%0d', ('.a', '.b')),
    'defaults': ('typedef struct { int a = 5; string s = "new"; logic [3:0] b = 9; } T;',
                 (5, 'new', 9), lambda n: (n, f'v{n}', n % 16),
                 "'{{{0}, \"{1}\", 4'd{2}}}", '%0d/%s/%0d', ('.a', '.s', '.b')),
    'arrays': ('typedef struct { int v[2] = \'{3, 4}; byte b; } T;', (3, 4, 0),
               lambda n: (n, -n, n % 100), "'{{'{{{0}, {1}}}, {2}}}", '%0d/%0d/%0d',
               ('.v[0]', '.v[1]', '.b')),
    'nested': ('typedef struct { struct { shortint x = 2; bit [2:0] y; } i; real r = 0.5; } T;',
               (2, 0, 0.5), lambda n: (n, n % 8, n / 4), "'{{'{{{0}, 3'd{1}}}, {2}}}",
               '%0d/%0d/%0.2f', ('.i.x', '.i.y', '.r')),
    'handle': ('class C; int n; function new(int k); n = k; endfunction endclass\n'
               '  typedef struct { C c; int a = 1; } T;', (0, 1), lambda n: (n, n),
               "'{{make({0}), {1}}}", '%0d/%0d', ('id', '.a')),
}
PLACES = ('module', 'automatic', 'static', 'property', 'task')


class Design:
    def __init__(self, kind, place, seed):
        self.kind, self.place = kind, place
        self.random = random.Random(f'{kind}/{place}/{seed}')
        (self.declaration, self.fresh, self.member, self.pattern, self.format,
         self.paths) = TYPES[kind]
        self.numbers = itertools.count(self.random.randrange(1, 30), 3)
        self.expected = []

    def literal(self, value):
        return self.pattern.format(*value)

    def new_value(self):
        return self.member(next(self.numbers) % 90 + 1)

    def shown(self, value):
        parts = self.format.split('/')
        out = []
        for form, v in zip(parts, value):
            out.append('x' if v is None else form % v if form != '%s' else v)
        return '/'.join(out)

    def element_format(self, name):
        args = [f'id({name}.c)' if p == 'id' else name + p for p in self.paths]
        return ', '.join(args)

    def source(self, steps):
        rng = self.random
        prefix = 'o.' if self.place == 'property' else ''
        self.now = {'q': [], 'p': [], 'd': [], 'e': [], 'f': [self.fresh] * 3,
                    'g': [self.fresh] * 4, 'h': {}, 'x': self.fresh, 'y': self.fresh}
        now = self.now
        script = []

        def run_time(value):
            """A number that the design reads from a variable."""
            script.append(f'k{len(run_time.used) % 2} = {value};')
            run_time.used.append(value)
            return f'k{(len(run_time.used) - 1) % 2}'
        run_time.used = []

        def slice_of(name):
            array = now[name]
            size = len(array)
            if name in 'fg':
                low = rng.randrange(size)
                high = rng.randrange(low, size)
                forms = [f'{low}:{high}']
                width = high - low + 1
                forms.append(f'{low}+:{width}')
                forms.append(f'{high}-:{width}')
                if name == 'f':
                    at = run_time(low)
                    forms.append(f'{at}+:{width}')
                return f'{prefix}{name}[{rng.choice(forms)}]', array[low:high + 1]
            if name in 'de':
                if not size:
                    return f'{prefix}{name}', []
                low = rng.randrange(size)
                width = rng.randrange(1, size - low + 1)
                at = run_time(low)
                return f'{prefix}{name}[{rng.choice([str(low), at])}+:{width}]', \
                    array[low:low + width]
            low, high = rng.randrange(-1, size + 1), rng.randrange(-1, size + 2)
            text = rng.choice([f'{low}:{high}', f'{run_time(low)}:{high}', f'{low}:$'])
            last = size - 1 if text.endswith('$') else high
            return f'{prefix}{name}[{text}]', array[max(low, 0):max(last + 1, 0)]

        def item(arrays=True):
            """One item of a concatenation: its text and its elements."""
            form = rng.choice(['value', 'pattern', 'element', 'whole', 'slice', 'slice', 'entries',
                               'call'] if arrays else ['value', 'pattern', 'element', 'call'])
            if form == 'value':
                name = rng.choice('xy')
                return prefix + name, [now[name]]
            if form == 'pattern':
                value = self.new_value()
                return f"T'({self.literal(value)})", [value]
            if form == 'call':
                value = self.new_value()
                return f'same({self.literal(value)})', [value]
            if form == 'element':
                name = rng.choice([n for n in 'qpdefg' if now[n]])
                at = rng.randrange(len(now[name]))
                return f'{prefix}{name}[{at}]', [now[name][at]]
            if form == 'whole':
                name = rng.choice('qpdefg')
                return prefix + name, list(now[name])
            if form == 'entries':
                return prefix + 'h', [now['h'][key] for key in sorted(now['h'])]
            return slice_of(rng.choice('qpdefg'))

        def joined():
            items = [item() for _ in range(rng.randrange(1, 5))]
            text = '{' + ', '.join(t for t, _ in items) + '}'
            return text, [v for _, values in items for v in values]

        def source_array():
            """The value of a dynamic array or a queue, of any form."""
            form = rng.choice(['whole', 'joined', 'joined', 'slice', 'empty'])
            if form == 'whole':
                name = rng.choice('qpdefg')
                return prefix + name, list(now[name])
            if form == 'slice':
                return slice_of(rng.choice('qpdefg'))
            if form == 'empty':
                return '{}', []
            return joined()

        for _ in range(steps):
            form = rng.choice(['assign', 'assign', 'assign', 'fixed', 'element', 'member', 'push',
                               'pop', 'insert', 'delete', 'new', 'entry', 'argument', 'argument',
                               'find'])
            if form == 'assign':
                name = rng.choice('qpde')
                text, values = source_array()
                if len(values) > 12:
                    continue
                script.append(f'{prefix}{name} = {text};')
                now[name] = values
            elif form == 'fixed':
                name = rng.choice('fg')
                size = len(now[name])
                for _ in range(40):
                    before = len(script)
                    text, values = joined()
                    if len(values) == size:
                        break
                    del script[before:]
                else:
                    continue
                script.append(f'{prefix}{name} = {text};')
                now[name] = values
            elif form in ('element', 'member'):
                name = rng.choice([n for n in 'qpdefg' if now[n]])
                at = rng.randrange(len(now[name]))
                value = self.new_value()
                script.append(f'{prefix}{name}[{at}] = {self.literal(value)};')
                now[name][at] = value
            elif form == 'push':
                name = rng.choice('qp')
                text, values = item(arrays=False)
                if len(now[name]) > 10:
                    continue
                if rng.random() < 0.5:
                    script.append(f'{prefix}{name}.push_back({text});')
                    now[name] = now[name] + values
                else:
                    script.append(f'{prefix}{name}.push_front({text});')
                    now[name] = values + now[name]
            elif form == 'pop':
                name = rng.choice('qp')
                if now[name]:
                    script.append(f'{prefix}x = {prefix}{name}.pop_front();')
                    now['x'], now[name] = now[name][0], now[name][1:]
            elif form == 'insert':
                name = rng.choice('qp')
                at = rng.randrange(len(now[name]) + 1)
                text, values = item(arrays=False)
                script.append(f'{prefix}{name}.insert({at}, {text});')
                now[name] = now[name][:at] + values + now[name][at:]
            elif form == 'delete':
                name = rng.choice('qpde')
                script.append(f'{prefix}{name}.delete();')
                now[name] = []
            elif form == 'new':
                name, other = rng.choice('de'), rng.choice('de')
                size = rng.randrange(1, 6)
                script.append(f'{prefix}{name} = new[{size}]({prefix}{other});')
                now[name] = (now[other] + [self.fresh] * size)[:size]
            elif form == 'entry':
                key = rng.randrange(-3, 6)
                value = self.new_value()
                script.append(f'{prefix}h[{key}] = {self.literal(value)};')
                now['h'][key] = value
            elif form == 'find' and self.kind != 'handle':
                name, other = rng.choice('qp'), rng.choice('qpdefg')
                bound = rng.randrange(60)
                first = self.paths[0]
                script.append(f'{prefix}{name} = {prefix}{other}.find with (item{first} > {bound});')
                now[name] = [v for v in now[other] if v[0] > bound]
            elif form == 'argument':
                text, values = source_array()
                call = rng.choice(['text_of', 'queue_text', 'changed'])
                if text == '{}':
                    continue
                script.append(f'$display("%s", {call}({text}));')
                out = [self.shown(v) for v in values]
                if call == 'changed':
                    out.append(self.shown(self.fresh))
                self.expected.append(''.join(o + ' ' for o in out))
            if rng.random() < 0.6:
                script.append('show();' if self.place == 'property' or self.place in (
                    'module', 'static') else 'show(q, p, d, e, f, g, h, x);')
                self.show()
        names = 'T q[$], p[$], d[], e[], f[3], g[0:3], h[int], x, y; int k0, k1;'
        whole = 'ref T q[$], p[$], d[], e[], f[3], g[0:3], h[int], x'
        show = f'''  $write("q");
    foreach ({prefix}q[i]) $write(" {self.format}", {self.element_format(prefix + 'q[i]')});
    $write(" p"); foreach ({prefix}p[i]) $write(" {self.format}", {self.element_format(prefix + 'p[i]')});
    $write(" d"); foreach ({prefix}d[i]) $write(" {self.format}", {self.element_format(prefix + 'd[i]')});
    $write(" e"); foreach ({prefix}e[i]) $write(" {self.format}", {self.element_format(prefix + 'e[i]')});
    $write(" f"); foreach ({prefix}f[i]) $write(" {self.format}", {self.element_format(prefix + 'f[i]')});
    $write(" g"); foreach ({prefix}g[i]) $write(" {self.format}", {self.element_format(prefix + 'g[i]')});
    $write(" h"); foreach ({prefix}h[i]) $write(" %0d:{self.format}", i, {self.element_format(prefix + 'h[i]')});
    $display(" x {self.format}", {self.element_format(prefix + 'x')});'''
        id_function = '''  function automatic C make(int n); C c = new(n); return c; endfunction
  function automatic int id(C c); return c == null ? 0 : c.n; endfunction
''' if self.kind == 'handle' else ''
        arguments = 'x' not in self.place and self.place in ('automatic', 'task')
        head = f'''module top;
  {self.declaration}
{id_function}  function automatic T same(input T v); return v; endfunction
  function automatic string text_of(input T v[]);
    foreach (v[i]) text_of = {{text_of, $sformatf("{self.format} ", {self.element_format('v[i]')})}};
  endfunction
  function automatic string queue_text(input T v[$]);
    foreach (v[i]) queue_text = {{queue_text, $sformatf("{self.format} ", {self.element_format('v[i]')})}};
  endfunction
  function automatic string changed(input T v[]);
    T w[] = new[v.size() + 1](v);
    return text_of(w);
  endfunction
'''
        body = '\n    '.join(script)
        if self.place == 'property':
            return (head + f'  class O; {names} endclass\n  O o = new;\n'
                    f'  function automatic void show(); {show}\n  endfunction\n'
                    f'  int k0, k1;\n  initial begin\n    {body}\n  end\nendmodule\n')
        if arguments:
            signature = f'  task automatic show({whole});\n  {show}\n  endtask\n'
            if self.place == 'task':
                return (head + signature + f'  task automatic run();\n    {names}\n    {body}\n'
                        '  endtask\n  initial run();\nendmodule\n')
            return (head + signature + '  initial begin\n    automatic '
                    + names.replace('; int', '; automatic int') + f'\n    {body}\n  end\nendmodule\n')
        where = names if self.place == 'module' else ''
        if self.place == 'module':
            return (head + f'  {where}\n  function automatic void show(); {show}\n  endfunction\n'
                    f'  initial begin\n    {body}\n  end\nendmodule\n')
        # Static variables of a package.
        package = head.replace('module top;', 'package types;') + f'  {names}\nendpackage\n'
        return (package + 'module top; import types::*;\n'
                f'  function automatic void show(); {show}\n  endfunction\n'
                f'  initial begin\n    {body}\n  end\nendmodule\n')

    def show(self):
        line = []
        for name in 'qpdefg':
            line.append(' '.join([name] + [self.shown(v) for v in self.now[name]]))
        entries = [f'{key}:{self.shown(self.now["h"][key])}' for key in sorted(self.now['h'])]
        line.append(' '.join(['h'] + entries))
        line.append('x ' + self.shown(self.now['x']))
        self.expected.append(' '.join(line))


def run(kirimasim, work, name, source, tier):
    path = work / f'{name}.sv'
    path.write_text(source)
    return subprocess.run([kirimasim, f'--tier={tier}', '--bounds-check=off', str(path)], cwd=work,
                          capture_output=True, text=True, timeout=300)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--seeds', type=int, default=4)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--steps', type=int, default=30)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', type=Path)
    parser.add_argument('--type')
    args = parser.parse_args()
    failures = []

    def one(task):
        kind, place, seed = task
        design = Design(kind, place, seed)
        source = design.source(args.steps)
        name = f'{kind}_{place}_{seed}'
        made = run(args.kirimasim, work, name, source, 'vm')
        got = made.stdout.splitlines()
        if made.returncode == 0 and got == design.expected:
            return []
        line = next((k for k, pair in enumerate(itertools.zip_longest(got, design.expected))
                     if pair[0] != pair[1]), 0)
        return [f'{name}: exit {made.returncode}, line {line + 1}:\n  {got[line:line + 1]}\n  '
                f'{design.expected[line:line + 1]}\n{made.stderr[:700]}']

    with tempfile.TemporaryDirectory() as scratch:
        work = args.keep or Path(scratch)
        work.mkdir(parents=True, exist_ok=True)
        kinds = [args.type] if args.type else list(TYPES)
        tasks = [(k, p, s) for s in range(args.first, args.first + args.seeds)
                 for k in kinds for p in PLACES]
        with ThreadPoolExecutor(args.jobs) as pool:
            for problems in pool.map(one, tasks):
                failures += problems
    for failure in failures[:20]:
        print(failure)
    print(f'{len(tasks)} designs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
