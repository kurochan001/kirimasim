#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Negative controls of tools/random_programs.py (TEST_SUITE.md, "Random
programs"): it fails, and names the seed and the run, when one run prints
one wrong digit, crashes or refuses the program, when Icarus prints something
else, and when Icarus refuses most programs. Stand-ins run kirimasim and put
each mistake in, also in the place of Icarus, so Icarus is not needed."""

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

TOOL = Path(__file__).resolve().parents[2] / "tools" / "random_programs.py"
# Each reads the mistake from a file beside it.
COMMON = """#!{python}
import pathlib, re, subprocess, sys
here = pathlib.Path(__file__).parent
mistake = (here / "mistake").read_text()
def kirimasim(*options):
    p = subprocess.run([{exe!r}, *options], capture_output=True, text=True)
    return p.returncode, p.stdout, p.stderr
def wrong(shown):
    # One digit of the last line.
    digit = shown.rstrip()[-1]
    return shown.rstrip()[:-1] + ("1" if digit == "0" else "0") + "\\n"
"""
KIRIMASIM = COMMON + """
code, out, err = kirimasim(*sys.argv[1:])
if sys.argv[1] == mistake.partition(": ")[0] and sys.argv[-1] != "i.sv":
    what = mistake.partition(": ")[2]
    if what == "wrong":
        out = wrong(out)
    elif what == "crash":
        sys.exit(139)
    elif what == "refuses":
        code, out, err = 2, "", "x.sv:1:1: error: unsupported: something"
if mistake == "spelling" and sys.argv[-1] == "i.sv":
    out = wrong(out)
if sys.argv[-1] in ("objects.sv", "--load-sir=objects.sir"):
    # A common error in every mode must still differ from the model.
    if mistake == "objects all" and sys.argv[1] != "--dump-sir=1":
        out = wrong(out)
    if mistake == "objects native" and sys.argv[1] == "--tier=native":
        out = wrong(out)
    if mistake == "objects saved" and sys.argv[1] == "--load-sir=objects.sir":
        out = wrong(out)
    if mistake == "objects dump" and sys.argv[1] == "--dump-sir=1":
        code = 3
sys.stdout.write(out)
sys.stderr.write(err)
sys.exit(code)
"""
IVERILOG = COMMON + """
if mistake in ("Icarus refuses", "objects native"):
    sys.exit("i.sv:1: sorry: something")
pathlib.Path("x.vvp").write_text(pathlib.Path("i.sv").read_text())
"""
VVP = COMMON + """
pathlib.Path("v.sv").write_text(pathlib.Path("x.vvp").read_text())
code, out, err = kirimasim("--tier=vm", "v.sv")
shown = wrong(out) if mistake == "Icarus" else out
sys.stdout.write(shown + "i.sv:1: $finish called at 1 (1s)\\n")
"""
# mistake: what the line of the seed says, or None when nothing is wrong.
EXPECTED = {
    "none": None,
    "--tier=native: wrong": "--tier=native x.sv differs from the VM: line ",
    "--load-sir=x.sir: wrong": "--load-sir=x.sir differs from the VM: line ",
    "--tier=vm: crash": "--tier=vm x.sv: exit code 139",
    "--tier=native: refuses": "--tier=native x.sv: exit code 2: x.sv:1:1: error: unsupported",
    "spelling": "--tier=vm i.sv differs from the VM: line ",
    "Icarus": "differs from Icarus: line ",
    "Icarus refuses": "refused: i.sv:1: sorry: something",
    "objects all": "--tier=vm objects.sv differs from the Python model: line ",
    "objects native": "--tier=native objects.sv differs from the Python model: line ",
    "objects saved": "--load-sir=objects.sir differs from the Python model: line ",
    "objects dump": "--dump-sir=1 objects.sv: exit code 3",
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", required=True, type=lambda p: str(Path(p).resolve()))
    args = ap.parse_args()
    bad = 0
    with tempfile.TemporaryDirectory() as work:
        here = Path(work)
        for name, source in (("kirimasim", KIRIMASIM), ("iverilog", IVERILOG), ("vvp", VVP)):
            (here / name).write_text(source.format(python=sys.executable, exe=args.kirimasim))
            os.chmod(here / name, 0o755)
        replay = subprocess.check_output([sys.executable, str(TOOL), "--print-objects", "7"],
                                         text=True)
        for mistake, expected in EXPECTED.items():
            (here / "mistake").write_text(mistake)
            p = subprocess.run([sys.executable, str(TOOL), "--kirimasim", str(here / "kirimasim"),
                                "--iverilog", str(here / "iverilog"), "--first", "7",
                                "--count", "1", "--out", str(here / "kept")],
                               capture_output=True, text=True, check=False)
            found = [line for line in p.stdout.splitlines() if line.startswith("seed 7: ")]
            if expected is None:
                good = (p.returncode == 0 and not found and
                        "object programs: 1 from seed 7: 1 match the model, 0 wrong" in p.stdout)
            elif mistake.startswith("objects "):
                kept = here / "kept" / "7.objects.sv"
                model = here / "kept" / "7.objects.expected"
                good = (p.returncode == 1 and "object seed 7: " + expected in p.stdout
                        and kept.exists() and kept.read_text().partition("\n")[2] == replay
                        and model.exists() and len(model.read_text().splitlines()) == 30)
            else:
                good = (p.returncode == 1 and len(found) == 1
                        and found[0].startswith("seed 7: " + expected)
                        and (mistake == "Icarus refuses" or (here / "kept" / "7.sv").exists()))
            if not good:
                bad += 1
                print(f"{mistake}: exit code {p.returncode}\n{p.stdout}{p.stderr}", file=sys.stderr)
            for kept in (here / "kept").glob("*"):
                kept.unlink()
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
