#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Real literals at the ends of the range of a double (IEEE 1800-2023 5.7.2):
subnormal ones are in range and get no warning; one that becomes zero or
infinite gets one. The axes: the value x where the literal is written.
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

SMALL, LARGE = "real-underflow", "real-overflow"
# The literal, the bits of its double, and the warning it gets.
VALUES = {
    "4.9e-324": ("0000000000000001", None),
    "3.0e-324": ("0000000000000001", None),
    "1.0e-310": ("000012688b70e62b", None),
    "2.2250738585072009e-308": ("000fffffffffffff", None),
    "2.2250738585072014e-308": ("0010000000000000", None),
    "1.7976931348623157e308": ("7fefffffffffffff", None),
    "2.0e-324": ("0000000000000000", SMALL),
    "1.0e-400": ("0000000000000000", SMALL),
    "1.0e400": ("7ff0000000000000", LARGE),
}
# How the literal L is written; the text goes before the line that prints r.
PLACES = {
    "variable": "real r = L;",
    "parameter": "localparam real r = L;",
    "expression": "real r; initial r = 0.0 + L;",
    "argument": "function real same(real x); return x; endfunction real r; initial r = same(L);",
    "constant function": "function automatic real same(real x); return x; endfunction "
                         "localparam real r = same(L);",
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kirimasim", type=lambda p: str(Path(p).resolve()))
    exe = ap.parse_args().kirimasim
    bad, count = [], 0
    with tempfile.TemporaryDirectory() as folder:
        for place, text in PLACES.items():
            lines, wanted, warnings = [], [], []
            for i, (literal, (bits, warning)) in enumerate(VALUES.items()):
                lines.append(f"module m{i}; {text.replace('L', literal)} "
                             f'initial #1 $display("%h", $realtobits(r)); endmodule')
                wanted.append(bits)
                if warning:
                    warnings.append((i + 1, warning))
            lines += ["module top;", *(f"  m{i} u{i}();" for i in range(len(VALUES))), "endmodule"]
            (Path(folder) / "x.sv").write_text("\n".join(lines) + "\n")
            for tier in ("vm", "native"):
                ran = subprocess.run([exe, f"--tier={tier}", "x.sv"], cwd=folder, text=True,
                                     capture_output=True, timeout=120, check=False)
                count += 1
                given = [(int(n), name) for n, name in
                         re.findall(r"^x\.sv:(\d+):\d+: warning: .*\[-W([a-z-]+)\]$", ran.stderr, re.M)]
                if ran.returncode != 0 or ran.stdout.splitlines() != wanted or given != warnings:
                    bad.append(f"{place} {tier}: exit code {ran.returncode}, "
                               f"{ran.stdout.splitlines()} {given} {ran.stderr[-200:]}")
    for line in bad:
        print(line, file=sys.stderr)
    print(f"real literals: {count} runs, {len(bad)} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
