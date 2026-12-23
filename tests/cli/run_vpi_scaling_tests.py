#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check that the cost of a VPI routine stays the same over a run.

IEEE 1800-2023 clauses 36 and 38 set no cost for the VPI routines, but a
routine whose cost grows with the handles made before it makes a run's time
grow with the square of its callbacks (#198). The plug-in
tests/probes/vpi/handle_scaling.c runs a chain of cbAfterDelay callbacks, a
step a tick, and adds to every step the routines of one row below. It
prints the median cost of a step early in the run and late in it; the late
one may be at most LIMITS times the early one. On macOS the cost is the
instructions of the process, which other programs do not change: beside a
load of 100 and more, the time of a late step of row 8 went from 3 to 32
microseconds with the same instructions (2026-12-24). Elsewhere it is the
time. Timing is noisy, so a row gets up to three runs, and passes when one
of them does; a cost that grows fails them all, and a run more than twice
over the limit is not repeated.
"""
import argparse
from pathlib import Path
import sys
import tempfile

from run_vpi_tests import build_plugin, ROOT
import bounded_run

DESIGN = '''`timescale 1ps/1ps
module top;
  real r = 0.0;
  logic [7:0] v = 0;
  logic [7:0] mem [0:65535];
  logic [7:0] a, b, c;
  initial if ($test$plusargs("MODE=9")) forever #1 $scaling_argument(mem[1]);
endmodule
'''
# What each step does besides registering the next step and releasing the
# handle of that registration (+MODE of the plug-in).
ROWS = {
    0: 'nothing more',
    1: 'a cbReadOnlySynch callback, its handle released',
    2: 'vpi_put_value of a real variable',
    3: 'a cbValueChange callback registered, told of a change and removed',
    4: 'vpi_handle_by_name of a variable and of an absent name, the handle released',
    5: 'vpi_handle_by_index of an element not asked for before, the handle released',
    6: 'vpi_iterate and vpi_scan of the variables of a module',
    7: 'a scheduled vpi_put_value returning an event, its handle released',
    8: 'a cbValueChange callback that removes itself when told of a change',
    9: 'a system task reading an element of a memory through vpi_iterate',
    10: 'a vpi_put_value with transport delay 0, done before the next step',
}
STEPS = 48000
# How much slower a late step may be than an early one. With a cost that
# grows with the handles made before, the code before #198 gave 4.5 to 11
# at 48000 steps; a constant cost gives about 1. Instructions repeat within
# 5%, so they get a lower limit than the time.
LIMITS = {'ns': 3.0, 'instructions': 1.5}
# A median below this many nanoseconds or instructions a step counts as this
# much, as shorter times are too noisy to compare.
FLOOR = 2000


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--cc', default='cc')
    args = parser.parse_args()
    failed = []
    with tempfile.TemporaryDirectory(prefix='vpi scaling ') as tmp:
        root = Path(tmp)
        plugin = root/'handle_scaling.vpi'
        build_plugin(args.cc, ROOT/'tests/probes/vpi/handle_scaling.c', plugin)
        (root/'top.sv').write_text(DESIGN)
        for mode, what in ROWS.items():
            tries, passed = [], False
            for _ in range(3):
                ran = bounded_run.run([str(args.kirimasim.resolve()), '--top=top',
                                       '--vpi='+str(plugin), 'top.sv', f'+MODE={mode}',
                                       f'+STEPS={STEPS}'], cwd=root, timeout=120)
                lines = [s for s in ran.stdout.splitlines() if s.startswith('SCALING ')]
                diagnostics = [s for s in ran.stderr.splitlines()
                               if not s.startswith('kirimasim: info:')]
                if ran.returncode != 0 or len(lines) != 1 or diagnostics:
                    tries.append(f'exit {ran.returncode}, {ran.stdout!r}, {diagnostics!r}')
                    break
                early, late, unit = lines[0].split()[2:]
                early, late = int(early), int(late)
                tries.append(f'{early} then {late} {unit} a step')
                ratio = late / max(early, FLOOR)
                if ratio <= LIMITS[unit]:
                    passed = True
                    break
                if ratio > 2 * LIMITS[unit]:
                    break  # far beyond noise: no need to try again
            if not passed:
                failed.append(mode)
            print(f'{mode} ({what}): {"; ".join(tries)}', flush=True)
    print(f'VPI scaling: {len(ROWS) - len(failed)}/{len(ROWS)} rows kept their cost')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
