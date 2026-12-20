#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Negative controls of run_composition_tests.py (TEST_SUITE.md): it fails,
and names the case, when a simulator gives one wrong value, crashes on one
case, refuses a case without a position, refuses a case that has to work, or
prints a warning. A stand-in runs kirimasim and puts each mistake in."""

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

TOOL = Path(__file__).resolve().parent / "run_composition_tests.py"
STAND_IN = """#!{python}
import re, subprocess, sys
mistake = {mistake!r}
text = open("x.sv").read()
line = next((i for i, l in enumerate(text.splitlines(), 1) if "task automatic case_3()" in l), None)
p = subprocess.run([{exe!r}, *sys.argv[1:]], capture_output=True, text=True)
out, err, code = p.stdout, p.stderr, p.returncode
if line and mistake == "value":
    out = re.sub("^3: c3", "3: c2", out, flags=re.M)
elif line and mistake == "crash":
    sys.exit(139)
elif line and mistake == "no position":
    out, err, code = "", "kirimasim: error: unsupported: something", 2
elif line and mistake == "refusal":
    out, err, code = "", f"x.sv:{{line}}:3: error: unsupported: something", 2
elif line and mistake == "warning":
    err += f"x.sv:{{line}}:3: warning: something"
sys.stdout.write(out)
sys.stderr.write(err)
sys.exit(code)
"""
# The third case of the first place: a nonblocking assignment to a member.
CASE = "variable | member | <=: "
EXPECTED = {"none": None, "value": "failed: ", "crash": "failed: exit code 139",
            "no position": "failed: exit code 2", "refusal": "unsupported: something, and REFUSED",
            "warning": "failed: exit code 0"}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", required=True, type=lambda p: str(Path(p).resolve()))
    args = ap.parse_args()
    bad = 0
    with tempfile.TemporaryDirectory() as work:
        for mistake, expected in EXPECTED.items():
            stand_in = Path(work) / "kirimasim"
            stand_in.write_text(STAND_IN.format(python=sys.executable, exe=args.kirimasim,
                                                mistake=mistake))
            os.chmod(stand_in, 0o755)
            p = subprocess.run([sys.executable, str(TOOL), "--kirimasim", str(stand_in),
                                "--places", "variable"],
                               capture_output=True, text=True, check=False)
            named = [l for l in p.stderr.splitlines() if l.startswith(CASE)]
            good = (p.returncode == 0 and not p.stderr if expected is None else
                    p.returncode == 1 and len(named) == 1 and expected in named[0])
            if not good:
                bad += 1
                print(f"{mistake}: exit code {p.returncode}\n{p.stdout}{p.stderr}", file=sys.stderr)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
