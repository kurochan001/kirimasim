#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Declarations of nettypes through the VPI, and the nets that have them.

IEEE 1800-2023 6.6.7, 37.16 (detail 11) and 37.23: a nettype has the typespec
of its data type, the function that resolves its nets and, when it is another
name of a nettype, that nettype; a net says that it is of a nettype and a part
of one that it is a part, which no driver has. Random designs cross the data
type, the function, chains of names and the scope of the declaration with the
form of the net and its drivers.
"""

import argparse
import concurrent.futures
import pathlib
import random
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]

# The data types: how a nettype names each, its typespec, a value, and the
# parts of a net of it.
DATA = {
    'real': ('real', 'vpiRealTypespec:', '1.5', ()),
    'shortreal': ('shortreal', 'vpiShortRealTypespec:', '0.5', ()),
    'scalar': ('logic', 'vpiLogicTypespec:', "1'b1", ()),
    'vector': ('logic [3:0]', 'vpiLogicTypespec:', "4'b0110", ('[3]', '[0]')),
    'packed': ('pair_t', 'vpiStructTypespec:pair_t', "5'b10110", ('.a', '.b', '.a[1]')),
    'loose': ('sample_t', 'vpiStructTypespec:sample_t', "'{2.5, 4'b0011}", ('.r', '.v', '.v[2]')),
    'enumerated': ('color_t', 'vpiEnumTypespec:color_t', 'G', ()),
}
TYPES = '''  typedef struct packed { logic [1:0] a; logic [2:0] b; } pair_t;
  typedef struct { real r; logic [3:0] v; } sample_t;
  typedef enum logic [1:0] { R, G, B } color_t;
'''


class Design:
    def __init__(self, seed):
        draw = random.Random(seed)
        self.lines, self.scopes = {}, ['pk', 't', 't.g', 't.u']
        self.expected = {scope: [] for scope in self.scopes}
        self.functions, nettypes = [], []
        text = {scope: [] for scope in self.scopes}
        for number in range(draw.randint(4, 9)):
            scope = draw.choice(self.scopes)
            name = f'n{number}'
            # What is seen in the scope: its own, those of the package and,
            # in the generate block, those of the module.
            seen = [one for one in nettypes if one['scope'] in ('pk', scope) or
                    (scope == 't.g' and one['scope'] == 't')]
            if seen and draw.random() < 0.4:
                target = draw.choice(seen)
                one = dict(target, name=name, scope=scope, alias=target['name'])
                spelled = target['name']
                if target['scope'] == 'pk' and scope != 'pk' and draw.random() < 0.5:
                    spelled = 'pk::' + spelled
                text[scope].append((number, f'nettype {spelled} {name};'))
            else:
                data = draw.choice(tuple(DATA))
                kind = DATA[data][0]
                function = f'f{number}' if draw.random() < 0.5 else None
                if function:
                    self.functions.append(
                        f'  function automatic {kind} {function}(input {kind} d[]);\n'
                        f'    return d[0];\n  endfunction\n')
                one = {'name': name, 'scope': scope, 'data': data, 'function': function,
                       'alias': None}
                ending = f' with {function}' if function else ''
                text[scope].append((number, f'nettype {kind} {name}{ending};'))
            nettypes.append(one)
        nets, checks = {scope: [] for scope in self.scopes}, []
        for number, one in enumerate(draw.sample(nettypes, min(len(nettypes), 5))):
            places = {'pk': ('t', 't.g', 't.u'), 't': ('t', 't.g')}.get(one['scope'],
                                                                      (one['scope'],))
            scope = draw.choice(places)
            name, value, parts = f'w{number}', DATA[one['data']][2], DATA[one['data']][3]
            path = f'{scope}.{name}'
            count = draw.choice((0, 1, 2)) if one['function'] else draw.choice((0, 1))
            if draw.random() < 0.3:
                nets[scope].append(f'{one["name"]} {name} [0:1];')
                nets[scope] += [f'assign {name}[1] = {value};'] * count
                checks.append((path, 'vpiNettypeNet', count))
                checks.append((f'{path}[0]', 'vpiNettypeNet', 0))
                name, path = f'{name}[1]', f'{path}[1]'
            else:
                nets[scope].append(f'{one["name"]} {name};')
                nets[scope] += [f'assign {name} = {value};'] * count
            checks.append((path, 'vpiNettypeNet', count))
            checks += [(path + part, 'vpiNettypeNetSelect', 0) for part in parts]
        checks.append(('t.plain', 'vpiWire', 1))
        # The source, by scope, so that the line of each declaration is known.
        out = ['package pk;'] + TYPES.splitlines() + ''.join(self.functions).splitlines()

        def put(scope):
            for number, line in text[scope]:
                out.append('  ' + line)
                one = nettypes[number]
                function = f'vpiFunction:{one["function"]}' if one['function'] else '-'
                alias = f'vpiNettypeDecl:{one["alias"]}' if one['alias'] else '-'
                self.expected[scope].append(
                    f'  {one["name"]} vpiNettypeDecl typespec={DATA[one["data"]][1]} '
                    f'with={function} alias={alias} line={len(out)}')
            out.extend('  ' + line for line in nets[scope])

        put('pk')
        out += ['endpackage', 'module inner;', '  import pk::*;']
        put('t.u')
        out += ['endmodule', 'module t;', '  import pk::*;', '  wire plain = 1;', '  inner u();']
        put('t')
        out.append('  if (1) begin : g')
        put('t.g')
        out += ['  end', '  initial #1 begin']
        out += [f'    $nettypes("{scope}");' for scope in self.scopes]
        out += [f'    $nets("{path}");' for path, _, _ in checks]
        out += ['  end', 'endmodule']
        self.source = '\n'.join(out) + '\n'
        lines = []
        for scope in self.scopes:
            lines += [scope] + self.expected[scope]
        lines += [f'{path} {kind}/{kind} drivers={count} local={count}'
                  for path, kind, count in checks]
        self.output = '\n'.join(lines) + '\n'


def run(executable, library, seed, tier):
    design = Design(seed)
    with tempfile.TemporaryDirectory(prefix='vpi_nettype_') as where:
        path = pathlib.Path(where) / 't.sv'
        path.write_text(design.source)
        result = subprocess.run([executable, f'--vpi={library}', f'--tier={tier}', str(path)],
                                capture_output=True, text=True, cwd=where, timeout=300,
                                check=False)
    if result.returncode == 0 and result.stdout == design.output:
        return None
    return (f'design {seed}, {tier}: exit code {result.returncode}\n{result.stderr[-1500:]}\n'
            f'{design.source}--- expected\n{design.output}--- got\n{result.stdout}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--cc', required=True)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--count', type=int, default=120)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--verbose', action='store_true')
    args = parser.parse_args()
    executable = str(pathlib.Path(args.kirimasim).resolve())
    with tempfile.TemporaryDirectory(prefix='vpi_nettype_') as where:
        library = pathlib.Path(where) / 'nettypes.vpi'
        flags = (['-dynamiclib', '-Wl,-undefined,dynamic_lookup'] if sys.platform == 'darwin'
                 else ['-shared'])
        subprocess.run([args.cc, '-std=c11', '-fPIC', '-Wall', '-Wextra', '-Werror',
                        f'-I{ROOT / "src/kernel/include"}',
                        str(ROOT / 'tests/probes/vpi/nettypes.c'), *flags, '-o', str(library)],
                       check=True)
        # Every design runs in the interpreter, one of ten in generated code.
        work = [(seed, tier) for seed in range(args.first, args.first + args.count)
                for tier in (('vm', 'native') if seed % 10 == 0 else ('vm',))]
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            results = list(pool.map(lambda item: run(executable, library, *item), work))
    failures = [result for result in results if result is not None]
    for failure in failures if args.verbose else failures[:3]:
        print(failure, file=sys.stderr)
    print(f'{len(work)} runs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
