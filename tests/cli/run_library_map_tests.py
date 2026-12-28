#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Library maps and the library search order (IEEE 1800-2023 33.3, 33.6.1,
33.8.1; CLI.md 2.1, "Library maps").

The search matrix has one cell for each set of the libraries la, lb, lc and
work, defined in the libraries of its set. It crosses the order in which the
maps come with the way they are given and with -L, and a model below says
which library gives each cell: the libraries of -L in its order, then the
others in the order of their declarations, then work. The path matrix gives
each form of a file path (33.3.1) and the files it names; the other cases
give the choice of the top and the errors.
"""

import argparse
import concurrent.futures
import itertools
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import bounded_run  # noqa: E402

LIBRARIES = ('la', 'lb', 'lc')
PLACES = (*LIBRARIES, 'work')
SETS = [s for n in range(1, 5) for s in itertools.combinations(PLACES, n)]


def cell(places):
    return 'in_' + '_'.join(places)


def cells(place):
    """The source of a library: the cells of the sets that hold it."""
    return ''.join(f'module {cell(s)}; initial $display("%l"); endmodule\n'
                   for s in SETS if place in s)


TOP = 'module top;\n' + ''.join(f'  {cell(s)} u_{i}();\n' for i, s in enumerate(SETS)) + 'endmodule\n'
SEARCH_FILES = {**{f'{lib}/cells.sv': cells(lib) for lib in LIBRARIES}, 'work.sv': cells('work'),
                'top.sv': TOP}


def chosen(order):
    """What each cell prints: its library is the first of `order` that has it."""
    lines = []
    for s in SETS:
        library = next(place for place in order if place in s)
        lines.append(f'{library}.{cell(s)}')
    return lines


def search_cases():
    """(name, files, arguments, expected lines, expected error)"""
    orders = [None, ['lb'], ['lc', 'la'], ['work'], ['lc', 'work', 'lb', 'la']]
    for maps in itertools.permutations(LIBRARIES):
        declared = [f'library {lib} {lib}/*.sv;\n' for lib in maps]
        for given in ('separate', 'one', 'included', 'file', 'listed'):
            files = dict(SEARCH_FILES)
            sources = ['work.sv', 'top.sv']
            if given in ('separate', 'file', 'listed'):
                files.update({f'{lib}.map': text for lib, text in zip(maps, declared)})
                arguments = [f'--libmap={lib}.map' for lib in maps]
                if given == 'listed':  # The files are on the command line too (33.3.3).
                    arguments = [word for lib in maps for word in ('--libmap', f'{lib}.map')]
                    sources += [f'{lib}/cells.sv' for lib in reversed(maps)]
            elif given == 'one':
                files['all.map'] = ''.join(declared)
                arguments = ['--libmap=all.map']
            else:  # The included map comes in the place of its include (33.3.2).
                files['first.map'] = declared[0] + 'include maps/second.map;\n' + declared[2]
                files['maps/second.map'] = f'library {maps[1]} ../{maps[1]}/cells.sv;\n'
                arguments = ['--libmap=first.map']
            for number, order in enumerate(orders):
                named = [word for lib in order or [] for word in
                         ([f'-L{lib}'] if number % 2 else ['-L', lib])]
                search = [*(order or []), *(p for p in (*maps, 'work') if p not in (order or []))]
                words = [*arguments, *named, *sources]
                case = dict(files)
                if given == 'file':
                    case['args.f'] = '\n'.join(words) + '\n'
                    words = ['-f', 'args.f']
                yield (f'search {"".join(l[1] for l in maps)} {given} {number}', case, words,
                       chosen(search), None)


# The files that each form of a path names, among these. One module each,
# named for the path of its file.
TREE = ['here.sv', 'a1.sv', 'a22.sv', 'lib/a1.sv', 'lib/b.v', 'lib/deep/a1.sv',
        'lib/deep/more/c.sv', 'other/a1.sv']
PATHS = {
    'here.sv': ['here.sv'], './here.sv': ['here.sv'], 'lib/deep/a1.sv': ['lib/deep/a1.sv'],
    '*.sv': ['here.sv', 'a1.sv', 'a22.sv'], 'a?.sv': ['a1.sv'], 'lib/': ['lib/a1.sv', 'lib/b.v'],
    'lib/*': ['lib/a1.sv', 'lib/b.v'], '*/a1.sv': ['lib/a1.sv', 'other/a1.sv'],
    'lib/.../a1.sv': ['lib/a1.sv', 'lib/deep/a1.sv'],
    'lib/.../*.sv': ['lib/a1.sv', 'lib/deep/a1.sv', 'lib/deep/more/c.sv'],
    'other/../lib/b.v': ['lib/b.v'], '"lib/b.v"': ['lib/b.v'],
    'lib/b.v, other/a1.sv': ['lib/b.v', 'other/a1.sv'],
}


def module(path):
    return 'm_' + path.replace('/', '_').replace('.', '_')


def path_cases():
    files = {'root/' + p: f'module {module(p)}; initial $display("%l"); endmodule\n' for p in TREE}
    for number, (path, named) in enumerate(PATHS.items()):
        top = 'module top;\n' + ''.join(f'  {module(p)} u{i}();\n' for i, p in enumerate(named))
        case = {**files, 'root/lib.map': f'library lx {path};\n', 'top.sv': top + 'endmodule\n'}
        yield (f'path {number}', case, ['--libmap=root/lib.map', 'top.sv'],
               [f'lx.{module(p)}' for p in named], None)
        other = next(p for p in TREE if p not in named)
        case = {**case, 'top.sv': f'module top; {module(other)} u(); endmodule\n'}
        yield (f'path {number} no more', case, ['--libmap=root/lib.map', 'top.sv'], None,
               f"unknown module '{module(other)}'")


def rank_cases():
    """33.3.1.1: a file name before a wildcard before a directory; two
    libraries at one rank are an error."""
    forms = {'name': 'cells/pick.sv', 'wildcard': 'cells/p*.sv', 'directory': 'cells/'}
    source = {'cells/pick.sv': 'module pick; initial $display("%l"); endmodule\n',
              'top.sv': 'module top; pick u(); endmodule\n'}
    for (i, first), (j, second) in itertools.product(enumerate(forms), repeat=2):
        files = {**source, 'l.map': f'library first {forms[first]};\nlibrary second {forms[second]};\n'}
        error = "file matches multiple libraries ('first' and 'second')" if i == j else None
        yield (f'rank {first} {second}', files, ['--libmap=l.map', 'top.sv'],
               None if error else ['first.pick' if i < j else 'second.pick'], error)
        # One library may name a file more than once.
        same = f'library first {forms[first]}, {forms[second]};\n'
        apart = f'library first {forms[first]};\nlibrary first {forms[second]};\n'
        for how, text in (('same', same), ('apart', apart)):
            yield (f'rank {first} {second} {how}', {**source, 'l.map': text},
                   ['--libmap=l.map', 'top.sv'], ['first.pick'], None)


def top_cases():
    """The top and its config, in work, in a library and in a map
    (33.4.1.1, 33.5.4; UNSPECIFIED_BEHAVIOR.md N9)."""
    pick = 'module pick; initial $display("%l"); endmodule\n'
    files = {'la/p.sv': pick, 'lb/p.sv': pick, 'top.sv': 'module top; pick u(); endmodule\n',
             'l.map': 'library la la/*.sv;\nlibrary lb lb/*.sv;\n', 'lt/t.sv': 'module t; pick u(); '
             'endmodule\n', 'lt.map': 'include l.map;\nlibrary lt lt/*.sv;\n'}
    config = 'config {}; design {}; default liblist lb; endconfig\n'
    for name, more, words, expected in (
            ('none', {}, ['--libmap=l.map', 'top.sv'], 'la'),
            ('config', {'c.sv': config.format('c', 'top')}, ['--libmap=l.map', 'top.sv', 'c.sv'], 'lb'),
            # A config takes the place of the order of -L (33.8.1).
            ('config and -L', {'c.sv': config.format('c', 'top')},
             ['--libmap=l.map', '-Lla', 'top.sv', 'c.sv'], 'lb'),
            # A map may hold configs (33.3.1); they are chosen by name alone.
            ('config of a map', {'c.map': 'include l.map;\n' + config.format('c', 'work.top')},
             ['--libmap=c.map', 'top.sv'], 'la'),
            ('config of a map by name', {'c.map': 'include l.map;\n' + config.format('c', 'work.top')},
             ['--libmap=c.map', '--top=c', 'top.sv'], 'lb'),
            ('top of a library', {}, ['--libmap=lt.map', '--top=lt.t'], 'la'),
            ('top of a library and -L', {}, ['--libmap=lt.map', '-Llb', '--top=lt.t'], 'lb'),
            ('config of a library', {'lt/c.sv': config.format('c', 't')},
             ['--libmap=lt.map', '--top=lt.c'], 'lb'),
            # The files of a library that are on the command line too.
            ('config of a listed library', {'lt/c.sv': config.format('c', 't')},
             ['--libmap=lt.map', 'lt/t.sv', 'lt/c.sv'], 'lb'),
            ('module of a listed config', {'lt/c.sv': config.format('c', 't')},
             ['--libmap=lt.map', '--top=t', 'lt/t.sv', 'lt/c.sv'], 'lb'),
            ('module and library of a listed config', {'lt/c.sv': config.format('c', 't')},
             ['--libmap=lt.map', '--top=lt.t', 'lt/t.sv', 'lt/c.sv'], 'lb'),
            ('module of a config in work', {'c.sv': config.format('c', 'lt.t')},
             ['--libmap=lt.map', '--top=lt.t', 'c.sv'], 'lb'),
            # The config names a cell of another library than --top does.
            ('module of no config', {'c.sv': config.format('c', 'top')},
             ['--libmap=lt.map', '--top=lt.t', 'top.sv', 'c.sv'], 'la'),
            # `use work.c:config` uses the config of work, not that of lt.
            ('used config of the other library',
             {'lt/c.sv': config.format('c', 't'), 'c.sv': config.format('c', 'top'),
              'd.sv': 'module over; top u(); endmodule\nconfig d; design over; '
              'cell top use work.c:config; endconfig\n'},
             ['--libmap=lt.map', '--top=d', 'top.sv', 'c.sv', 'd.sv', 'lt/c.sv'], 'lb')):
        yield f'top {name}', {**files, **more}, words, [f'{expected}.pick'], None
    # Two top configs with one name, in two libraries.
    two = {**files, 'c.sv': config.format('c', 'lt.t'), 'lt/c.sv': config.format('c', 't')}
    yield ('top two configs', two, ['--libmap=lt.map', 'c.sv', 'lt/c.sv'], None,
           "a second config 'c' in the sources, after 'c'; name the one to use with --top")
    yield ('top one of two configs', two, ['--libmap=lt.map', '--top=lt.c', 'c.sv', 'lt/c.sv'],
           ['lb.pick'], None)


def other_cases():
    files = {'top.sv': 'module top; m u(); endmodule\n',
             'm.sv': '`include "v.svh"\nmodule m; initial $display("%l", `V); endmodule\n',
             'i1/v.svh': '`define V " i1"\n', 'i2/v.svh': '`define V " i2"\n'}
    yield ('incdir', {**files, 'l.map': 'library lx m.sv -incdir i1;\n'},
           ['--libmap=l.map', '-Ii2', 'top.sv'], ['lx.m i1'], None)
    yield ('no incdir', {**files, 'l.map': 'library lx m.sv;\n'},
           ['--libmap=l.map', '-Ii2', 'top.sv'], ['lx.m i2'], None)
    # The files of a wildcard come in the order of their names (#449), so
    # that the variables of their packages start in that order everywhere.
    names = ['b', 'z', 'a10', 'a9', 'C', 'k']
    packages = {f'p/{n}.sv': f'package p_{n}; function automatic int f(); $display("{n}"); return 1; '
                f'endfunction int v = f(); endpackage\n' for n in names}
    use = 'module top; initial #1 $display("%0d", ' + ' + '.join(f'p_{n}::v' for n in names) + \
        '); endmodule\n'
    ordered = [*sorted(names), str(len(names))]
    yield ('order of a map', {**packages, 'top.sv': use, 'l.map': 'library lp p/*.sv;\n'},
           ['--libmap=l.map', 'top.sv'], ordered, None)
    simple = {'top.sv': 'module top; initial $display("%l"); endmodule\n'}
    for name, more, words, error in (
            ('unknown library', {}, ['-Lnone', 'top.sv'],
             '-Lnone: no source file is in a library of this name'),
            ('library without files', {'l.map': 'library lx none/*.sv;\n'},
             ['--libmap=l.map', '-L', 'lx', 'top.sv'],
             '-Llx: no source file is in a library of this name'),
            ('missing map', {}, ['--libmap=none.map', 'top.sv'], "'none.map': No such file"),
            ('missing file', {'l.map': 'library lx none.sv;\n'}, ['--libmap=l.map', 'top.sv'],
             "'none.sv': No such file"),
            ('missing include', {'l.map': 'include none.map;\n'}, ['--libmap=l.map', 'top.sv'],
             "'none.map': No such file"),
            ('map of itself', {'l.map': 'include l.map;\n'}, ['--libmap=l.map', 'top.sv'],
             'includes itself recursively'),
            ('module in a map', {'l.map': 'module m; endmodule\n'}, ['--libmap=l.map', 'top.sv'],
             'l.map:1:1: error: '),
            ('no map', {}, ['top.sv', '--libmap'], '--libmap needs a value'),
            ('empty map', {}, ['top.sv', '--libmap='], '--libmap needs a nonempty file'),
            ('empty library', {}, ['top.sv', '-L', ''], '-L needs a nonempty library name')):
        yield name, {**simple, **more}, words, None, error
    yield 'library work', simple, ['-Lwork', 'top.sv'], ['work.top'], None


def run_case(binary, case):
    name, files, words, expected, error = case
    with tempfile.TemporaryDirectory(prefix='kirimasim-library-map-') as temp:
        directory = Path(temp)
        for path, text in files.items():
            (directory / path).parent.mkdir(parents=True, exist_ok=True)
            (directory / path).write_text(text)

        def run(*command):
            return bounded_run.run([binary, *command], cwd=directory, timeout=120)
        if error is not None:
            for command in ([], ['parse']):
                ran = run(*command, *words)
                if ran.returncode != 2 or error not in ran.stderr or ran.stdout:
                    return f'{name} {command}: exit {ran.returncode}, not the error {error!r}:\n' \
                        f'{ran.stdout[:300]}{ran.stderr[:900]}'
            return None
        ran = run(*words)
        if ran.returncode != 0 or ran.stdout.splitlines() != expected:
            return f'{name}: exit {ran.returncode}, expected {expected}, got ' \
                f'{ran.stdout.splitlines()}\n{ran.stderr[:900]}'
        if name.startswith('search'):
            return None
        # The names stay in saved SIR, and the other commands take the options.
        saved = run('--dump-sir=1', *words)
        (directory / 'saved.sir').write_text(saved.stdout)
        ran = run('--load-sir=saved.sir')
        if ran.returncode != 0 or ran.stdout.splitlines() != expected:
            return f'{name} from saved SIR: exit {ran.returncode}, got {ran.stdout[:500]}{ran.stderr[:500]}'
        for command in ('parse', 'inspect'):
            if (ran := run(command, *words)).returncode != 0:
                return f'{name} {command}: exit {ran.returncode}\n{ran.stderr[:500]}'
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--case', action='append')
    args = parser.parse_args()
    binary = str(args.kirimasim.resolve())
    every = [*search_cases(), *path_cases(), *rank_cases(), *top_cases(), *other_cases()]
    assert len({case[0] for case in every}) == len(every)
    selected = [case for case in every if not args.case or case[0] in args.case]
    assert selected
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: run_case(binary, case), selected) if f]
    for failure in failures:
        print(failure)
    print(f'library maps: {len(selected) - len(failures)}/{len(selected)} cases passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
