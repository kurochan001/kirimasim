#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""A design runs as before with --vpi-delays when nothing writes a delay
(CLI.md 2.2; VPI_SPEC.md, "Paths between modules"): the option only gives the
input and inout ports of instances delays of their own, which are 0. Every
design of tests/suite with a port runs with the option and without it, in the
VM, and one of every FEW with generated code too; what it prints, its messages
and its exit code are the same, but for the lines of STARTS. Else only a waveform
tells the runs apart: a port with a delay of its own is a net of its own, with
its own code."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import bounded_run  # noqa: E402
from run_suite_test import comparison_stderr, other_files, running_options  # noqa: E402
from suite_header import read_header  # noqa: E402

FEW = 40
# What differs before the first output of a delayed three-state gate: the port of
# this design is a net of its own with the option, so the gate behind it drives a
# network, where it starts at x (VALUE_SEMANTICS.md 5.3; VPI_SPEC.md, the table of
# "Paths between modules").
STARTS = {'tests/suite/nets/three_state_gate_start.sv':
          ('1 ports    HiZ StX\n', '1 ports    StX StX\n')}


def designs():
    for file in sorted((ROOT / 'tests/suite').rglob('*.sv')):
        text = file.read_text(errors='replace')
        if len(re.findall(r'^\s*module\b', text, re.M)) < 2 or \
                not re.search(r'\b(input|inout)\b', text):
            continue
        meta, _ = read_header(file)
        if meta.get('type') != 'simulation' or 'should_fail_because' in meta or \
                'vpi_c' in meta or 'dpi_c' in meta or '$fgets' in text:
            continue
        yield file, [*(f'--top={top}' for top in meta.get('top_module', '').split()),
                     *running_options(meta), *other_files(file, meta), str(file),
                     *meta.get('args', '').split()]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    rows = [(file, options, 'vm') for file, options in designs()]
    rows += [(file, options, 'native') for file, options, _ in rows[::FEW]]

    def run(row):
        file, options, tier = row
        ran = []
        with tempfile.TemporaryDirectory(prefix='path delays ') as folder:
            # Messages can name the folder, which is the same one for both.
            work = Path(folder) / 'run'
            for option in ([], ['--vpi-delays']):
                work.mkdir()
                made = bounded_run.run([exe, '--tier=' + tier, *option, *options], cwd=work,
                                       timeout=120)
                ran.append((made.returncode, made.stdout, comparison_stderr(made.stderr)))
                work.rename(Path(folder) / f'before{len(ran)}')
        code, output, messages = ran[0]
        name = file.relative_to(ROOT).as_posix()
        if name in STARTS:
            before, after = STARTS[name]
            assert output.count(before) == 1, output
            output = output.replace(before, after)
        if (code, output, messages) == ran[1]:
            return None
        return f'{file.relative_to(ROOT)} {tier}: exit {ran[0][0]}, and {ran[1][0]} with the ' \
            f'option\n{ran[1][2][-400:]}'

    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(run, rows) if f]
    for failure in failures:
        print(failure, flush=True)
    print(f'--vpi-delays: {len(rows) - len(failures)}/{len(rows)} runs are the same')
    return 1 if failures or not rows else 0


if __name__ == '__main__':
    sys.exit(main())
