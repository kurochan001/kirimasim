#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Runs the part of the matrix of tools/gen_diagnostic_macro_place_matrix.py
that the suite cannot judge, and checks the result file of the rest (the
generator's docstring gives the rule and the axes).

For each design of tests/cli/diagnostic_macro_place/ (an unsupported
construct), from a copy in a temporary directory: the run ends with exit
code 2, the first error line on standard error is the one in the design's
.stderr file, and `first_error` of the result file (CLI.md 2.8) has kind
`unsupported` and the same file, line and column. For each design of the
suite part with :expected_error:, `first_error` has that line and column.
"""

import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
DATA = HERE / "diagnostic_macro_place"
SUITE = HERE.parent / "suite" / "syntax"
PREFIX = "diagnostic_macro_place_"
EXPECTED_ERROR = re.compile(r"^:expected_error: (\d+):(\d+): ", re.M)


def run(exe, source):
    """Runs the design from a copy and gives the exit code, the error lines
    and first_error of the result file."""
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        shutil.copy(source, work / source.name)
        proc = subprocess.run([exe, "--top=top", "--result=result.json", source.name], cwd=work,
                              capture_output=True, text=True, timeout=120)
        errors = [line for line in proc.stderr.splitlines()
                  if re.match(rf"^{re.escape(source.name)}:\d+:\d+: error: ", line)]
        result = json.loads((work / "result.json").read_text(encoding="utf-8"))
    return proc.returncode, errors, result.get("first_error", {})


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", required=True)
    args = ap.parse_args()
    failures = []
    unsupported = sorted(DATA.glob(PREFIX + "*.sv"))
    for source in unsupported:
        want = source.with_suffix(".stderr").read_text(encoding="utf-8").strip()
        code, errors, first = run(args.kirimasim, source)
        place = re.match(r"^[^:]+:(\d+):(\d+): ", want)
        line, column = int(place.group(1)), int(place.group(2))
        if code != 2:
            failures.append(f"{source.name}: exit code {code}, not 2")
        if not errors or errors[0] != want:
            failures.append(f"{source.name}: first error {errors[:1]}, not {want!r}")
        got = (first.get("kind"), first.get("file"), first.get("line"), first.get("column"))
        if got != ("unsupported", source.name, line, column):
            failures.append(f"{source.name}: first_error {got}")
    rejected = [p for p in sorted(SUITE.glob(PREFIX + "*.sv"))
                if EXPECTED_ERROR.search(p.read_text(encoding="utf-8"))]
    for source in rejected:
        m = EXPECTED_ERROR.search(source.read_text(encoding="utf-8"))
        code, _, first = run(args.kirimasim, source)
        got = (first.get("file"), first.get("line"), first.get("column"))
        if code != 2 or got != (source.name, int(m.group(1)), int(m.group(2))):
            failures.append(f"{source.name}: exit code {code}, first_error {got}")
    if not unsupported or not rejected:
        failures.append("no designs: run tools/gen_diagnostic_macro_place_matrix.py")
    for failure in failures:
        print(failure, file=sys.stderr)
    print(f"diagnostic macro place: {len(unsupported)} unsupported designs, {len(rejected)} result "
          f"files, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
