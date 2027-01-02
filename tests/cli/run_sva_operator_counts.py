#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check the assertion counters of the operator matrix (P5.4) and of the
matrices of several clocks, of the next global tick (P16 M5), of asynchronous
aborts and of recursive and output instances (P16 M6).

tools/gen_sva_operator_matrix.py and the generators of the other matrices,
gen_sva_multiclock_matrix.py, gen_sva_future_matrix.py,
gen_sva_abort_matrix.py and gen_sva_instance_matrix.py, write one suite test
per cell and, in sva_operator_counts.json and its like, the counters the
Annex F oracle expects: attempts, successes, vacuous successes, failures,
disabled and pending attempts (16.14.3, 16.14.8; UNSPECIFIED_BEHAVIOR L4 and
L7). The suite test compares
the action lines; this runs every cell with --stats=json on the VM, every
fourth also on the native tier and from saved SIR, and compares the
counters. It also dumps each cell's SIR and checks that the program numbers
its guards in the order the operands appear in the source, as SIR_SPEC 1
(NFR-6) requires on every compiler that builds kirimasim."""
import argparse
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SUITE = ROOT / "tests/suite/proc"
COUNTS = Path(__file__).resolve().parent
# A program in prefix form, and the guard numbers in it: after b, the
# aborts, thru, if and ifelse, and after the range of ncons and goto.
PROGRAM = re.compile(r'"(\((?:[a-z]+) [^"]*\))"')
GUARD = re.compile(r'\((?:b|a?accept|a?reject|thru|if|ifelse) (\d+)|\((?:ncons|goto) \d+ (?:\d+|\$) (\d+)')


def parts(program):
    """The sequences of the detectors at the head of a program, and the rest. A
    detector stands before the place that reads it, which its guards follow."""
    while head := re.match(r"\((?:detect|detecton \d+) \d+ \d+ ", program):
        depth = 0
        for end in range(head.end(), len(program)):
            depth += {"(": 1, ")": -1}.get(program[end], 0)
            if depth == 0:
                break
        yield program[head.end():end + 1]
        program = program[end + 1:].strip()
    yield program


def guards_in_order(sir):
    """The first program whose guards are not numbered left to right, or None."""
    for program in PROGRAM.findall(sir):
        for part in parts(program):
            numbers = [int(a or b) for a, b in GUARD.findall(part)]
            if numbers != sorted(set(numbers)):
                return program
    return None


def counters(command, cwd):
    run = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=120)
    if run.returncode != 0:
        return None, f"exit {run.returncode}: {run.stderr.strip()[-400:]}"
    lines = run.stdout.strip().splitlines()
    try:
        stats = json.loads(lines[-1])
    except (IndexError, json.JSONDecodeError):
        return None, "no --stats=json line"
    return {k.removeprefix("assertion."): v for k, v in stats.items()
            if k.startswith("assertion.")}, None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--counts", default="sva_operator_counts.json")
    parser.add_argument("--check-omissions", action="store_true",
                        help="also check counts when concurrent assertions are omitted")
    args = parser.parse_args()
    if args.check_omissions:
        import run_omit_concurrent_tests
        with tempfile.TemporaryDirectory() as work:
            run_omit_concurrent_tests.check(Path(args.kirimasim).resolve(), Path(work))
    expected = json.loads((COUNTS / args.counts).read_text())
    failures = 0
    with tempfile.TemporaryDirectory() as work:
        for index, (name, want) in enumerate(sorted(expected.items())):
            source = SUITE / f"{name}.sv"
            modes = [("vm", [args.kirimasim, "--stats=json", str(source)])]
            dump = subprocess.run([args.kirimasim, "--dump-sir=1", str(source)], cwd=work,
                                  capture_output=True, timeout=120)
            if dump.returncode != 0:
                print(f"{name}: SIR dump exited {dump.returncode}")
                failures += 1
                continue
            disorder = guards_in_order(dump.stdout.decode())
            if disorder:
                print(f"{name}: guards not in source order: {disorder}")
                failures += 1
            if index % 4 == 0:
                modes.append(("native", [args.kirimasim, "--tier=native", "--stats=json",
                                         str(source)]))
                saved = Path(work) / f"{name}.sir"
                saved.write_bytes(dump.stdout)
                modes.append(("saved SIR", [args.kirimasim, f"--load-sir={saved}",
                                            "--stats=json"]))
            for mode, command in modes:
                got, error = counters(command, work)
                if error:
                    print(f"{name} ({mode}): {error}")
                    failures += 1
                    continue
                wrong = {k: (v, got.get(k)) for k, v in want.items()
                         if k != "program" and got.get(k) != v}
                if wrong:
                    print(f"{name} ({mode}): {want['program']}")
                    for key, (w, g) in sorted(wrong.items()):
                        print(f"  {key}: expected {w}, got {g}")
                    failures += 1
    print(f"{len(expected)} cells, {failures} mismatches")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
