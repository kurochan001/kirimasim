#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_vpi_time_callback_matrix.py (P5.6 slice 1):
time callbacks in every region, writes in the read-only part, element value
changes and vpi_control against $stop and $finish."""
import argparse
import re
from concurrent.futures import ThreadPoolExecutor
import importlib.util
from pathlib import Path
import sys
import tempfile

from run_vpi_tests import ROOT, build_plugin
import bounded_run

spec = importlib.util.spec_from_file_location('matrix', ROOT / 'tools/gen_vpi_time_callback_matrix.py')
matrix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(matrix)

# A few cases also run on tier 2, with the ladder's nonblocking assignment
# made by a generated island.
NATIVE = ('startup_before_time_0', 'nba_sim_from_rw_now', 'start_sim_from_start_now',
          'end_scaled_task_10_now')


def diagnostics(stderr, *, call_site=False):
    """The lines of standard error other than the run's banner; with
    call_site, the line of $stop and $finish that names the source line
    too, which a VPI call has no counterpart of. The CPU time and memory
    that level 2 reports vary from run to run (SYSTEM_TASKS.md 10.2), so
    their line is kept without its values."""
    return [re.sub(r'^(kirimasim: info: usage cpu) \S+ s, memory \S+ bytes$', r'\1 <values>', line)
            for line in stderr.splitlines() if not line.startswith('kirimasim: info: kirimasim ')
            and not (call_site and (': $stop at ' in line or ': $finish at ' in line))]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--case', action='append')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    with tempfile.TemporaryDirectory(prefix='vpi time callbacks ') as tmp:
        root = Path(tmp)
        plugin = root / 'time_callbacks.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/time_callbacks.c', plugin)
        rows = [c for c in matrix.cases() if not args.case or c[0] in args.case]
        jobs = [(name, source, expected, plusargs, ()) for name, source, expected, plusargs in rows]
        jobs += [(name + '_native', matrix.island_variant(source), expected, plusargs,
                  ('--tier=native', f'--report-tier={name}.jsonl'))
                 for name, source, expected, plusargs in rows if name in NATIVE]

        def run(job):
            name, source, expected, plusargs, options = job
            path = root / (name + '.sv')
            path.write_text(source)
            ran = bounded_run.run([exe, *options, '--top=top', '--vpi=' + str(plugin), path.name,
                                   *plusargs], cwd=root, timeout=120)
            info = [line for line in diagnostics(ran.stderr) if not line.startswith('kirimasim: info:')]
            if '--tier=native' in options:
                report = (root / options[1].removeprefix('--report-tier=')).read_text()
                if '"native_calls":0' in report.splitlines()[0]:
                    return f'{name}: the island did not run natively'
            if ran.returncode == 0 and ran.stdout.splitlines() == expected and not info:
                return None
            return f'{name}: exit {ran.returncode}\nexpected {expected}\nactual   {ran.stdout.splitlines()}\n{info}'

        def control(case):
            name, through_vpi, through_task, options = case
            got = []
            for label, source in (('vpi', through_vpi), ('task', through_task)):
                path = root / f'{name}_{label}.sv'
                path.write_text(source)
                ran = bounded_run.run([exe, *options, '--vpi=' + str(plugin), path.name], cwd=root,
                                      timeout=60)
                lines = [s for s in ran.stdout.splitlines() if not s.endswith(' control=1')]
                got.append((ran.returncode, lines, diagnostics(ran.stderr, call_site=True)))
            if '--stop=error' in options:
                assert got[1][0] == 1, (name, got[1])
            return None if got[0] == got[1] else f'{name}: vpi {got[0]}\ntask {got[1]}'

        controls = [c for c in matrix.control_cases() if not args.case or c[0] in args.case]
        with ThreadPoolExecutor(args.jobs) as pool:
            failures = [f for f in [*pool.map(run, jobs), *pool.map(control, controls)] if f]
    for failure in failures:
        print(failure, flush=True)
    total = len(jobs) + len(controls)
    print(f'VPI time callbacks: {total - len(failures)}/{total} passed')
    return 1 if failures or not total else 0


if __name__ == '__main__':
    sys.exit(main())
