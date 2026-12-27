#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Matrix of $stop policies, levels and containers (SCHEDULER_SPEC.md 16.2), and
of the level of $stop and $finish as a value of the run (20.2, SYSTEM_TASKS.md 10.2)."""

import argparse
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bounded_run  # noqa: E402


def sources(level):
    body = f'$display("before"); $stop({level}); $display("after");'
    wrappers = {
        "initial": f"initial begin {body} end",
        "static_task": f"task t; {body} endtask initial t();",
        "automatic_task": f"task automatic t; {body} endtask initial t();",
        "function": f"function void f; {body} endfunction initial f();",
        "static_init": f"function int f; {body} return 7; endfunction int v = f();",
        "fork": f"initial fork begin {body} end join",
        "generate": f"if (1) begin : g initial begin {body} end end",
        "always": f"always begin #1; {body} $finish(0); end",
        "waiting_task": f"task automatic t; #1; {body} endtask initial t();",
    }
    for name, wrapper in wrappers.items():
        yield name, f'module top; {wrapper} final $display("final"); endmodule'
    yield "interface", f'''interface bus;
  initial begin {body} end
endinterface
module top; bus b(); final $display("final"); endmodule'''


# The level given by an expression of the run: its declarations, the expression,
# and the level that the call has. A value that is no level counts as 1.
VALUES = [
    ("int l = 0;", "l", 0), ("int l = 1;", "l", 1), ("int l = 2;", "l", 2), ("int l = 3;", "l", 1),
    ("byte l = -1;", "l", 1), ("logic [1:0] l = 2'b0x;", "l", 1), ("logic [1:0] l = 2'b10;", "l", 2),
    ("bit [99:0] l = 100'h1_0000_0000_0000_0000;", "l", 1), ("bit l = 1;", "l", 1),
    ("int q[$] = '{5, 2};", "q[1]", 2), ("int l = 1;", "l - 1", 0),
    ("int n = 0; function int next(); n++; return n; endfunction", "next() - 1", 0),
]


def levels(exe, root):
    """Yields what is wrong with each call whose level is a value of the run, or None."""
    source = root / "level.sv"
    for task in ("$finish", "$stop"):
        for declared, level, want in VALUES:
            for place in ("initial #1 {}", "task automatic t; {} endtask initial #1 t();",
                          "function void f; {} endfunction initial #1 f();"):
                call = f'begin $display("a"); {task}({level}); $display("late"); end'
                source.write_text(f"module top; {declared} {place.replace('{}', call)} endmodule")
                p = bounded_run.run([exe, str(source)], cwd=root, timeout=20)
                said = [s for s in p.stderr.splitlines()
                        if f"{task} at " in s or s.startswith("kirimasim: info: ")]
                kinds = ["at" if f"{task} at 1 ns" in s else "end" if s.endswith(" at 1 ns") else
                         "more" if s.startswith(("kirimasim: info: statistics", "kirimasim: info: usage"))
                         else "" for s in said if " seed=" not in s]
                need = {0: [], 1: ["at", "end"], 2: ["at", "end", "more", "more"]}[want]
                good = p.returncode == 0 and p.stdout == "a\n" and kinds == need
                yield None if good else f"{task}({level}) {declared} {place}: {p.returncode} {kinds}\n{p.stdout}{p.stderr}"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kirimasim", type=Path, required=True)
    exe = str(ap.parse_args().kirimasim.resolve())
    failures = []
    cases = 0
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        source = root / "stop.sv"
        for level in (0, 1, 2):
            for container, text in sources(level):
                source.write_text(text)
                for mode in (None, "finish", "ignore", "error"):
                    flags = [] if mode is None else [f"--stop={mode}"]
                    p = bounded_run.run([exe, "--stats=json", *flags, str(source)], cwd=root, timeout=20)
                    lines = p.stdout.splitlines()
                    want = ["before", *(["after"] if mode == "ignore" else []), "final"]
                    reason = ("finish" if container == "always" else "quiescent") if mode == "ignore" else "stop"
                    try:
                        counts = json.loads(lines[-1])
                    except (ValueError, IndexError):
                        counts = {}
                    reports = [s for s in p.stderr.splitlines() if s.startswith("kirimasim: info: statistics ")]
                    if (p.returncode != (1 if mode == "error" else 0) or lines[:-1] != want or
                            counts.get("sim.end_reason") != reason or
                            ("$stop at" in p.stderr) != (level != 0) or
                            len(reports) != (1 if level == 2 else 0)):
                        failures.append(f"{container} {level} {mode}: {p.returncode}\n{p.stdout}\n{p.stderr}")
                    if reports and json.loads(reports[0].split("statistics ", 1)[1]) != counts:
                        failures.append(f"{container} {level} {mode}: statistics differ")
                    cases += 1
        for mode in ("", "pause", "IGNORE", "-1", "finish,ignore"):
            p = bounded_run.run([exe, f"--stop={mode}", str(source)], cwd=root, timeout=20)
            if p.returncode != 2 or p.stdout or "needs finish, ignore or error" not in p.stderr:
                failures.append(f"invalid policy {mode}: {p.returncode}\n{p.stderr}")
            cases += 1
        for wrong in levels(exe, root):
            cases += 1
            if wrong is not None:
                failures.append(wrong)
    print(f"stop: {cases} checks, {len(failures)} failures")
    for failure in failures:
        print(failure)
    return bool(failures)


if __name__ == "__main__":
    raise SystemExit(main())
