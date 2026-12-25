#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""%p of containers in structures in containers, at any depth (IEEE 1800-2023
21.2.1.7; SYSTEM_TASKS.md 3.9; SIR_SPEC.md 5.9).

A design declares variables of types made from a fixed seed: one to three
containers (queue, dynamic, associative by int or string) around a structure
whose members are values, rows, structures and containers of values, one or two
deep. Statements build a value of each in one place, by its parts and by whole
elements (push_back, push_front, insert, an assignment), %p and %0p print it, and
pop_front takes the first element out of a queue. The text that they give is
worked out here; the spaces of %p are the implementation's, so tokens are
compared.

axes: place x containers around the structure x members"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import random
import re
import subprocess
import sys
import tempfile
from pathlib import Path

TOKEN = re.compile(r'"(?:\\.|[^"\\])*"|[A-Za-z_$][A-Za-z0-9_$]*|[0-9]+|[^\s]')
PLACES = ('module', 'automatic', 'property', 'method', 'input', 'ref')
AROUND = [list(c) for n in (1, 2, 3) for c in itertools.product('qdis', repeat=n)]
SCALARS = ('int', 'byte', 'string', 'logic [3:0]', 'color', 'shortreal')


class Types:
    """The types of a design, each with a name."""

    def __init__(self, rng):
        self.rng, self.lines, self.count = rng, ['typedef enum {RED, GREEN, BLUE} color;'], 0

    def name(self, text, dims=''):
        self.count += 1
        self.lines.append(f'typedef {text} t{self.count}{dims};')
        return f't{self.count}'

    def container(self, kind, element):
        dims = {'q': '[$]', 'd': '[]', 'i': '[int]', 's': '[string]'}[kind]
        return (kind, element, self.name(element[2] if element[0] != 'v' else element[1], dims))

    def scalar(self, keyed=False):
        # An element of an associative array is no real (not implemented yet).
        text = self.rng.choice(SCALARS[:-1] if keyed else SCALARS)
        return ('v', text, text)

    def member(self, depth, keyed):
        kind = self.rng.choice('vvccc' + 'r' * (not keyed) + 'n' * (depth > 0))
        if kind == 'v':
            return self.scalar(keyed)
        if kind == 'r':  # a row of integral values, which is one column
            return ('a', ('v', 'byte', 'byte'), self.name('byte', '[3]'))
        if kind == 'n':
            return self.record(keyed, depth - 1)
        kinds = [self.rng.choice('qdis') for _ in range(self.rng.choice((1, 1, 2)))]
        made = self.scalar(kinds[0] in 'is')
        for kind in kinds:
            made = self.container(kind, made)
        return made

    def record(self, keyed, depth=1):
        members = [self.member(depth, keyed) for _ in range(self.rng.randrange(1, 5))]
        text = ' '.join(f'{m[2]} m{k};' for k, m in enumerate(members))
        return ('r', members, self.name(f'struct {{ {text} }}'))


class Values:
    """Statements that build a value of a type, and the text of the value."""

    def __init__(self, rng):
        self.rng, self.count = rng, 0
        # The first element and the size of the last queue or dynamic array.
        self.first, self.length = None, 0

    def scalar(self, text):
        rng = self.rng
        if text == 'string':
            word = rng.choice(('', 'a', 'b c', "x:1, '{"))
            return f'"{word}"', f'"{word}"'
        if text == 'color':
            return (rng.choice(('RED', 'GREEN', 'BLUE')),) * 2
        if text == 'shortreal':
            return (rng.choice(('0.5', '2.25', '-1.5')),) * 2
        value = str(rng.randrange(0, 16) if text == 'logic [3:0]' else rng.randrange(-100, 100))
        return value, value

    def key(self, kind, used):
        while True:
            key = str(self.rng.randrange(-9, 30)) if kind == 'i' else \
                f'"{self.rng.choice("abcdefgh")}{self.rng.randrange(10)}"'
            if key not in used:
                return key

    def build(self, path, made, some=False):
        """(statements, named text, positional text); `some` for at least one element."""
        kind = made[0]
        if kind == 'v':
            literal, text = self.scalar(made[1])
            return f'{path} = {literal};', text, text
        if kind in 'ra':
            parts = made[1] if kind == 'r' else [made[1]] * 3
            each = [self.build(f'{path}.m{k}' if kind == 'r' else f'{path}[{k}]', m)
                    for k, m in enumerate(parts)]
            names = [f'm{k}:' if kind == 'r' else '' for k in range(len(parts))]
            return self.join(each, names, [''] * len(parts))
        n = self.rng.choice((1, 2, 3) if some else (0, 1, 2, 3))
        if kind in 'is':
            keys = []
            for _ in range(n):
                keys.append(self.key(kind, keys))
            keys.sort(key=int if kind == 'i' else lambda k: k.encode())
            each = []
            for key in keys:
                # Written as a whole, or by its parts when there is one to write.
                code, *texts = self.build(f'{path}[{key}]', made[1])
                if not code.strip() or self.rng.random() < 0.3:
                    code, *texts = self.temporary(made[1], f'{path}[{key}] = {{}};')
                each.append((code, *texts))
            return self.join(each, [f'{k}:' for k in keys], [f'{k}:' for k in keys])
        each = []
        if kind == 'd':
            each = [self.build(f'{path}[{k}]', made[1]) for k in range(n)]
        front = kind == 'q' and self.rng.random() < 0.3
        for k in range(n if kind == 'q' else 0):
            put = f'{path}.push_front({{}});' if front else \
                self.rng.choice((f'{path}.push_back({{}});', f'{path}.insert({k}, {{}});'))
            each.append(self.temporary(made[1], put))
        code, _, _ = self.join(each, [''] * n, [''] * n)
        each = each[::-1] if front else each
        _, named, positional = self.join(each, [''] * n, [''] * n)
        self.first, self.length = each[0][1] if each else None, n
        return (f'{path} = new[{n}]; {code}' if kind == 'd' and n else code), named, positional

    def temporary(self, made, use):
        """A variable of the type, built and then used as a whole."""
        self.count += 1
        name = f'e{self.count}'
        code, named, positional = self.build(name, made)
        return (f'begin automatic {made[2]} {name}; {code} {use.format(name)} end', named,
                positional)

    @staticmethod
    def join(each, names, keys):
        return (' '.join(code for code, _, _ in each),
                "'{" + ', '.join(n + named for n, (_, named, _) in zip(names, each)) + '}',
                "'{" + ', '.join(k + positional for k, (_, _, positional) in zip(keys, each)) + '}')


def design(place, seed):
    """Every arrangement of containers around a structure of its own."""
    rng = random.Random(f'{place} {seed}')
    types, values, body, inside, expected = Types(rng), Values(rng), [], [], []
    for k, around in enumerate(AROUND):
        made = types.record(around[-1] in 'is')
        for kind in reversed(around):
            made = types.container(kind, made)
        name = made[2]
        path = f'o.v{k}' if place in ('property', 'method') else f'v{k}'
        code, named, positional = values.build(path, made, some=True)
        shown = f'v{k}' if place in ('method', 'input', 'ref') else path
        show = f'$display("%p", {shown}); $display("%0p", {shown});'
        expected += [named, positional]
        if around[0] == 'q':  # An element is a structure or a container of them.
            element = made[1][2]
            show += (f' begin automatic {element} e = {shown}.pop_front(); $display("%p", e); '
                     f'$display("%0d", {shown}.size()); end')
            expected += [values.first, str(values.length - 1)]
        if place in ('property', 'method'):
            inside.append(f'{name} v{k};')
            if place == 'method':
                inside.append(f'function void show{k}; {show} endfunction')
                show = f'o.show{k}();'
            body.append(f'{code} {show}')
        elif place == 'module':
            inside.append(f'{name} v{k};')
            body.append(f'{code} {show}')
        elif place == 'automatic':
            inside.append(f'task automatic run{k}; {name} v{k}; {code} {show} endtask')
            body.append(f'run{k}();')
        else:
            inside.append(f'{name} w{k}; task automatic run{k}({place} {name} v{k}); {show} '
                          'endtask')
            body.append(f'{code.replace(path, f"w{k}")} run{k}(w{k});')
    if place in ('property', 'method'):
        head = ['class holder;', *inside, 'endclass', 'module top; holder o = new;']
    else:
        head = ['module top;', *inside]
    return '\n'.join([*types.lines, *head, 'initial begin', *body, 'end', 'endmodule']) + '\n', \
        expected


def check(args, place, seed):
    source, expected = design(place, seed)
    with tempfile.TemporaryDirectory() as folder:
        Path(folder, 'design.sv').write_text(source)
        for form in ('--tier=vm', '--tier=auto'):
            run = subprocess.run([args.kirimasim.resolve(), form, 'design.sv'], cwd=folder,
                                 capture_output=True, text=True, timeout=300)
            if run.returncode or ': error:' in run.stderr or ': warning:' in run.stderr:
                return f'{place} {seed}: exit {run.returncode}\n{run.stderr[-1500:]}'
            lines = run.stdout.splitlines()
            wrong = [f'- {want}\n+ {got}' for want, got in zip(expected, lines)
                     if TOKEN.findall(want) != TOKEN.findall(got)]
            if wrong or len(lines) != len(expected):
                return (f'{place} {seed}: {len(lines)} lines for {len(expected)}\n'
                        + '\n'.join(wrong[:3]))
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--seeds', type=int, default=6)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--print', metavar='PLACE', choices=PLACES)
    args = parser.parse_args()
    if args.print:
        print(design(args.print, 0)[0])
        return 0
    cases = list(itertools.product(PLACES, range(args.seeds)))
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: check(args, *case), cases) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    print(f'nested patterns: {len(cases) - len(failures)}/{len(cases)} designs, '
          f'{len(AROUND)} arrangements in each')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
