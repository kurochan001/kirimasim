#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check the assertion counters of the operator matrix (P5.4).

tools/gen_sva_operator_matrix.py writes one suite test per cell and, in
sva_operator_counts.json, the counters the Annex F oracle expects: attempts,
successes, vacuous successes, failures, disabled and pending attempts
(16.14.3, 16.14.8; UNSPECIFIED_BEHAVIOR L4 and L7). The suite test compares
the action lines; this runs every cell with --stats=json on the VM, every
fourth also on the native tier and from saved SIR, and compares the
counters."""
import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SUITE = ROOT / "tests/suite/proc"
COUNTS = Path(__file__).resolve().parent / "sva_operator_counts.json"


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
    args = parser.parse_args()
    expected = json.loads(COUNTS.read_text())
    failures = 0
    with tempfile.TemporaryDirectory() as work:
        for index, (name, want) in enumerate(sorted(expected.items())):
            source = SUITE / f"{name}.sv"
            modes = [("vm", [args.kirimasim, "--stats=json", str(source)])]
            if index % 4 == 0:
                modes.append(("native", [args.kirimasim, "--tier=native", "--stats=json",
                                         str(source)]))
                saved = Path(work) / f"{name}.sir"
                dump = subprocess.run([args.kirimasim, "--dump-sir=1", str(source)], cwd=work,
                                      capture_output=True, timeout=120)
                if dump.returncode != 0:
                    print(f"{name}: SIR dump exited {dump.returncode}")
                    failures += 1
                    continue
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
