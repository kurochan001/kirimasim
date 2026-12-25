#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run a matrix of the object model of VPI in the VM, with generated code and
from a saved design: that of tools/gen_vpi_model_matrix.py, the connections of
tools/gen_vpi_connection_matrix.py, the types of tools/gen_vpi_type_matrix.py,
the structures and packed arrays of tools/gen_vpi_aggregate_matrix.py, the
scopes of tools/gen_vpi_scope_matrix.py, the classes of
tools/gen_vpi_class_matrix.py, the assertions of
tools/gen_vpi_assertion_matrix.py, their callbacks and controls of
tools/gen_vpi_assertion_callback_matrix.py, the callbacks on statements of
tools/gen_vpi_statement_callback_matrix.py, the threads and frames of
tools/gen_vpi_thread_matrix.py, the objects of classes of
tools/gen_vpi_class_object_matrix.py, the processes that wait of
tools/gen_vpi_waiting_matrix.py, the paths between modules of
tools/gen_vpi_intermodule_matrix.py, the values of expressions of
tools/gen_vpi_expression_matrix.py, the writes to nets of
tools/gen_vpi_write_matrix.py, the elements of containers of
tools/gen_vpi_container_matrix.py or the delays of objects of
tools/gen_vpi_object_delay_matrix.py."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import difflib
import json
import importlib.util
from pathlib import Path
import sys
import tempfile

from run_vpi_tests import ROOT, build_plugin
import bounded_run

WAYS = ('vm', 'native', 'saved')
# The options that a run from a saved design needs again (CLI.md).
OF_THE_RUN = ('--bounds-check=', '--cond-x=', '--coverage=', '--code-coverage=')
# matrix: its generator and the application that asks a design.
MATRICES = {'model': ('gen_vpi_model_matrix.py', 'object_model.c'),
            'connection': ('gen_vpi_connection_matrix.py', 'connections.c'),
            'type': ('gen_vpi_type_matrix.py', 'types.c'),
            'aggregate': ('gen_vpi_aggregate_matrix.py', 'aggregates.c'),
            'scope': ('gen_vpi_scope_matrix.py', 'scopes.c'),
            'class': ('gen_vpi_class_matrix.py', 'classes.c'),
            'assertion': ('gen_vpi_assertion_matrix.py', 'assertions.c'),
            'callback': ('gen_vpi_assertion_callback_matrix.py', 'assertion_callbacks.c'),
            'statement': ('gen_vpi_statement_callback_matrix.py', 'statement_callbacks.c'),
            'thread': ('gen_vpi_thread_matrix.py', 'threads.c'),
            'object': ('gen_vpi_class_object_matrix.py', 'class_objects.c'),
            'waiting': ('gen_vpi_waiting_matrix.py', 'class_objects.c'),
            'path': ('gen_vpi_intermodule_matrix.py', 'intermodule.c'),
            'expression': ('gen_vpi_expression_matrix.py', 'expressions.c'),
            'write': ('gen_vpi_write_matrix.py', 'writes.c'),
            'container': ('gen_vpi_container_matrix.py', 'containers.c'),
            'delay': ('gen_vpi_object_delay_matrix.py', 'object_delays.c')}


def load(generator):
    spec = importlib.util.spec_from_file_location('matrix', ROOT / 'tools' / generator)
    matrix = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(matrix)
    return matrix


def covered(report):
    """The points of code coverage that were hit."""
    points = json.loads(report.read_text())['code']['points']
    return [f'points of coverage: {len(points)}'] + [
        f'covered {p["kind"]} {p["arm"]} at line {p["source"][1]}: {p["count"]}'.replace('  ', ' ')
        for p in points if p['count']]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--matrix', choices=MATRICES, default='model')
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--case', action='append')
    parser.add_argument('--way', action='append', choices=WAYS)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    generator, application = MATRICES[args.matrix]
    matrix = load(generator)
    always = getattr(matrix, 'OPTIONS', ())
    # Diagnostics of a run that the matrix has in another form.
    besides = ('kirimasim: info:', *getattr(matrix, 'BESIDES', ()))
    with tempfile.TemporaryDirectory(prefix='vpi model ') as tmp:
        root = Path(tmp)
        plugin = root / 'model.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi' / application, plugin)
        rows = [(*c, way) for c in matrix.cases() if not args.case or c[0] in args.case
                for way in args.way or WAYS]

        def run(row):
            # A case can have files of its own, and options.
            name, source, expected, *more, way = row
            options = more[0] if more else ()
            folder = root / (name + '_' + way)
            folder.mkdir()
            files = source if isinstance(source, dict) else {
                f'design{i or ""}.sv': text
                for i, text in enumerate([source] if isinstance(source, str) else source)}
            for file, text in files.items():
                (folder / file).write_text(text)

            def start(*options):
                return bounded_run.run([exe, '--vpi=' + str(plugin), *always, *options],
                                       cwd=folder, timeout=60)

            # A net of the matrix can have an output port and other drivers.
            design = ('--top=top', '-Wno-port-coercion', *options,
                      *(file for file in files if file.endswith('.sv')))
            if way == 'saved':
                saved = start('--dump-sir=1', *design)
                # An application can print before the design is saved.
                (folder / 'design.sir').write_text(saved.stdout[saved.stdout.find('sir 1'):])
                ran = start('--load-sir=design.sir', *(
                    option for option in options if option.startswith(OF_THE_RUN)))
            else:
                ran = start('--tier=' + way, *design)
            errors = [s for s in ran.stderr.splitlines() if not any(text in s for text in besides)]
            lines = ran.stdout.splitlines()
            if (folder / 'coverage.json').exists():
                lines += covered(folder / 'coverage.json')
            actual = getattr(matrix, 'arrange', list)(lines)
            if ran.returncode == 0 and actual == expected and not errors:
                return None
            difference = difflib.unified_diff(expected, actual, 'expected', 'actual', n=0,
                                              lineterm='')
            return '\n'.join([f'{name} {way}: exit {ran.returncode}', *difference, *errors])

        with ThreadPoolExecutor(args.jobs) as pool:
            failures = [f for f in pool.map(run, rows) if f]
    for failure in failures:
        print(failure, flush=True)
    print(f'VPI {args.matrix} matrix: {len(rows) - len(failures)}/{len(rows)} passed')
    return 1 if failures or not rows else 0


if __name__ == '__main__':
    sys.exit(main())
