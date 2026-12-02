#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Exercise process methods with chained and local receivers (issue 158).

IEEE 1800-2023 9.7 and 18.13 give self() the current process, whose
status is RUNNING and whose random sequence repeats after reseeding or
restoring its saved state. Each design is compiled alone: a process
variable elsewhere in the design could supply a missing source location.
"""

import itertools
import subprocess
import sys
import tempfile
from pathlib import Path


def design(scope, receiver, operation):
    methods = {
        "status": '$display("ok %0d", R.status() == process::RUNNING);',
        "seed": 'R.srandom(12); a = $urandom; R.srandom(12); b = $urandom; '
                '$display("ok %0d", a == b);',
        "state": 's = R.get_randstate(); a = $urandom; R.set_randstate(s); b = $urandom; '
                 '$display("ok %0d", a == b);',
    }
    body = ["int a, b; string s;"]
    if receiver == "local":
        body.extend(["process p;", "p = process::self();"])
    body.append(methods[operation].replace("R.", "p." if receiver == "local" else "process::self()."))
    block = "\n    ".join(body)
    scopes = {
        "initial": f"initial begin\n    {block}\n  end",
        "task": f"task automatic run();\n    {block}\n  endtask\n  initial run();",
        "fork": f"initial fork begin\n    {block}\n  end join",
    }
    return f"module top;\n  {scopes[scope]}\nendmodule\n"


def main():
    binary = Path(sys.argv[1]).resolve()
    failed = 0
    with tempfile.TemporaryDirectory() as directory:
        for scope, receiver, op in itertools.product(("initial", "task", "fork"),
                                                     ("local", "chained"), ("status", "seed", "state")):
            path = Path(directory) / f"{scope}_{receiver}_{op}.sv"
            path.write_text(design(scope, receiver, op))
            case = subprocess.run([binary, path.name], cwd=directory, text=True, capture_output=True,
                                  timeout=60)
            if case.returncode or case.stdout.splitlines() != ["ok 1"]:
                failed += 1
                print(f"{path.stem}: exit {case.returncode}\n{case.stdout}{case.stderr}", file=sys.stderr)
    return bool(failed)


if __name__ == "__main__":
    raise SystemExit(main())
