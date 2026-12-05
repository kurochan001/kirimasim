#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the clocking block matrix on the native tier and from saved SIR.

tools/gen_clocking_matrix.py writes one suite test per cell with its
expected output, and the suite runs each on the VM from source. This runs
every eighth cell, every inout cell, about a quarter of the cells whose
output is a net, about a quarter of the cells through a virtual interface
and every one of them whose handle changes while an access is pending on
the native tier and from saved SIR, and compares the output with the same
expected file (P5.4 slices 2 and 3; SIR_SPEC 5.13)."""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SUITE = ROOT / "tests/suite/cb"


def output(command, cwd):
    run = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=300)
    if run.returncode != 0:
        return None, f"exit {run.returncode}: {run.stderr.strip()[-400:]}"
    lines = [line for line in run.stdout.splitlines()
             if not line.startswith("kirimasim:") and "$finish" not in line]
    return "".join(line + "\n" for line in lines), None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True)
    args = parser.parse_args()
    sources = sorted(SUITE.glob("cbm_*.sv"))
    chosen = [s for i, s in enumerate(sources)
              if i % 8 == 0 or s.stem.startswith("cbm_inout") or
              ("_net_" in s.stem and i % 4 == 1) or
              (s.stem.startswith("cbm_vif_") and (i % 4 == 2 or s.stem.endswith("_switch")))]
    failures = 0
    with tempfile.TemporaryDirectory() as work:
        cache = Path(work) / "cache"
        for source in chosen:
            want = source.with_suffix(".expected").read_text()
            saved = Path(work) / f"{source.stem}.sir"
            dump = subprocess.run([args.kirimasim, "--dump-sir=1", str(source)], cwd=work,
                                  capture_output=True, timeout=120)
            if dump.returncode != 0:
                print(f"{source.stem}: SIR dump exited {dump.returncode}")
                failures += 1
                continue
            saved.write_bytes(dump.stdout)
            # Each design ends by 100 ns; the bound ends a run that hangs.
            modes = (("native", [args.kirimasim, "--tier=native", f"--cache-dir={cache}",
                                 "--max-time=1us", str(source)]),
                     ("saved SIR", [args.kirimasim, "--max-time=1us", f"--load-sir={saved}"]))
            for mode, command in modes:
                got, error = output(command, work)
                if error or got != want:
                    print(f"{source.stem} ({mode}): {error or repr(got)}")
                    failures += 1
    print(f"{len(chosen)} of {len(sources)} cells, {failures} mismatches")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
