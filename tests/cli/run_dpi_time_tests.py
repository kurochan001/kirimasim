#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check DPI time for explicit, selected and global scopes across saved designs."""

import argparse
import itertools
from pathlib import Path
import subprocess
import tempfile


def design(unit, precision, exponent, fine):
    # The final delay crosses 2**32 global ticks in each design.
    lines = [
        "module child;", f"  timeunit {unit}; timeprecision {precision};",
        "  if (1) begin : box logic marker; initial marker = 1; end",
        "endmodule", "module top;",
        "  timeunit 1us; timeprecision 1ns;",
        "  child a(); child b();",
        '  import "DPI-C" context function int query_time(input string name,',
        "      input int global_exp, u, p, input longint unsigned ticks, input real elapsed);",
        "  int status;",
        "  initial begin",
    ]
    ticks = 0
    for delta in (0, 1, 5000000):
        if delta:
            lines.append(f"    #{delta};")
        ticks += delta * 10 ** (-6 - fine)
        for name in ("top", "top.a", "top.b", "top.a.box", "top.b.box"):
            u, p = (-6, -9) if name == "top" else (exponent, fine)
            elapsed = ticks / 10 ** (u - fine)
            lines += [
                f'    status = query_time("{name}", {fine}, {u}, {p}, 64\'d{ticks}, {elapsed});',
                f'    if (status) $fatal(1, "{name} ticks {ticks} status %0d", status);',
            ]
    return "\n".join([*lines, '    $display("passed");', "  end", "endmodule", ""])


def check(exe, library, work):
    def run(*args):
        result = subprocess.run([exe, "--cache-dir=" + str(work / "cache"), *args],
                                cwd=work, capture_output=True, text=True, timeout=45)
        assert result.returncode == 0, (args, result.stdout, result.stderr)
        return result.stdout

    for params in (("1ns", "100ps", -9, -10), ("10ps", "1ps", -11, -12),
                   ("100ps", "10fs", -10, -14), ("1ps", "1fs", -12, -15)):
        sv, saved = work / "scope.sv", work / "scope.sir"
        sv.write_text(design(*params))
        saved.write_text(run("--dump-sir=1", sv))
        load = "--load-sir=" + str(saved)
        assert run("--dump-sir=1", load) == saved.read_text()
        for tier, arg in itertools.product(("vm", "native"), (sv, load)):
            assert run("--tier=" + tier, "-sv_lib", library, arg) == "passed\n", (params, tier)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="dpi time ") as tmp:
        check(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(tmp))
