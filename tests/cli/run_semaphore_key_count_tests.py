#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Check semaphore request counts after conversion to int (1800-2023 15.3).

A negative initial balance is valid. A negative argument of put() or get()
raises a design error that ends the run; one of try_get(), whose result
15.3.4 gives, reports the error as $error does, returns 0 and the run goes
on (SCHEDULER_SPEC 16.2, approved 2026-12-14, #209). The final procedure
measures the balance after the operation, including on the error path.
"""

import itertools
import subprocess
import sys
import tempfile
from pathlib import Path


def design(method, argument, task):
    call = f"bucket.{method}({argument});"
    if method == "try_get":
        call = "got = " + call
    lines = ["module top;", "  semaphore bucket;", "  int got = -1;"]
    if task:
        lines += ["  task automatic request();", "    " + call, "  endtask"]
    lines += ["  initial begin", "    bucket = new(-2);", "    bucket.put(4);",
              "    request();" if task else "    " + call,
              '    $display("returned %0d", got);', "  end",
              "  final begin", "    int left;", "    left = 0;",
              "    repeat (4) left += bucket.try_get(1);",
              '    $display("remaining %0d", left);', "  end", "endmodule"]
    return "\n".join(lines) + "\n", lines.index("    " + call) + 1


def main():
    binary = Path(sys.argv[1]).resolve()
    failed = 0
    # The int formal interprets the unsigned spelling as -1, too.
    arguments = [("-1", -1), ("32'sh8000_0000", -(1 << 31)),
                 ("32'hffff_ffff", -1), ("0", 0), ("1", 1)]
    with tempfile.TemporaryDirectory() as directory:
        for method, (expression, count), task, tier in itertools.product(
                ("put", "get", "try_get"), arguments, (False, True), ("vm", "native")):
            source, line = design(method, expression, task)
            path = Path(directory) / "top.sv"
            path.write_text(source)
            result = subprocess.run([binary, f"--tier={tier}", path.name], cwd=directory,
                                    capture_output=True, text=True, timeout=20)
            errors = [s for s in result.stderr.splitlines() if ": error:" in s]
            if count < 0:
                stdout = ["returned 0", "remaining 2"] if method == "try_get" else ["remaining 2"]
                ok = (result.returncode == (0 if method == "try_get" else 2)
                      and result.stdout.splitlines() == stdout and len(errors) == 1
                      and f"top.sv:{line}: error: negative semaphore key count" in errors[0])
            else:
                balance = 2 + count if method == "put" else 2 - count
                returned = 1 if method == "try_get" else -1
                ok = (result.returncode == 0 and not errors and
                      result.stdout.splitlines() == [f"returned {returned}", f"remaining {balance}"])
            if not ok:
                failed += 1
                print(f"{method}({expression}), task={task}, tier={tier}: exit {result.returncode}"
                      f"\n{result.stdout}{result.stderr}", file=sys.stderr)
    return bool(failed)


if __name__ == "__main__":
    raise SystemExit(main())
