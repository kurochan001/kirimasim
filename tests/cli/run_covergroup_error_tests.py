#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""The run-time errors of covergroups are errors of the design (IEEE 1800-2023
8.4, 19.3, 19.7; SCHEDULER_SPEC.md 16.2): each stops the run with exit code 2
and a message at its statement. Every use of a null handle, of a variable of a
module and of the property of an object whose constructor does not construct
the covergroup, and the option values that a covergroup does not take. What
needs no instance goes on. In both tiers, from the source and from SIR.
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

DESIGN = """module top;
  bit clk;
  class c; bit [1:0] v;
    covergroup g @(edge clk); v: coverpoint v; w: coverpoint v[0]; x: cross v, w; endgroup
    function new(bit made); if (made) g = new; endfunction
  endclass
  bit [1:0] v;
  covergroup m; v: coverpoint v; w: coverpoint v[0]; x: cross v, w; endgroup
  covergroup k(int weight, int least); option.weight = weight; option.at_least = least;
    coverpoint v; endgroup
  m n, good = new; c h = new(0), made = new(1); k built;
  int covered, total; real r; string s;
  initial begin
    $display("before");
    %s;
    $display("after");
  end
endmodule
"""
NULL = "null covergroup handle access"
# What needs the instance of {h}.
USES = {
    "sample": "{h}.sample()", "start": "{h}.start()", "stop": "{h}.stop()",
    "name": '{h}.set_inst_name("a")', "query": "r = {h}.get_inst_coverage()",
    "counts": "r = {h}.get_inst_coverage(covered, total)",
    "point_start": "{h}.v.start()", "point_stop": "{h}.v.stop()",
    "point_query": "r = {h}.v.get_inst_coverage()", "cross_stop": "{h}.x.stop()",
    "cross_query": "r = {h}.x.get_inst_coverage()", "read": "total = {h}.option.goal",
    "read_text": "s = {h}.option.comment", "write": "{h}.option.goal = 5",
    "write_text": '{h}.option.comment = "a"', "read_point": "total = {h}.v.option.weight",
    "write_point": "{h}.v.option.weight = 5", "write_cross": "{h}.x.option.at_least = 5",
}
# What takes the type of the handle, or the handle alone.
WITHOUT = {
    "type_query": "r = {h}.get_coverage()", "type_counts": "r = {h}.get_coverage(covered, total)",
    "point_type_query": "r = {h}.v.get_coverage()", "type_option": "{h}.type_option.goal = 5",
    "read_type_option": "total = {h}.v.type_option.weight",
    "compared": "if ({h} != null) {h}.sample()",
}
VALUES = {
    "weight": ("{h}.option.weight = -1", "a negative coverage option.weight"),
    "point_weight": ("{h}.v.option.weight = -1", "a negative coverage option.weight"),
    "type_weight": ("{h}.type_option.weight = -1", "a negative coverage type_option.weight"),
    "cross_type_weight": ("{h}.x.type_option.weight = -1",
                          "a negative coverage type_option.weight"),
    "least": ("{h}.option.at_least = 0", "unsupported: a coverage option.at_least below 1"),
    "point_least": ("{h}.v.option.at_least = -3",
                    "unsupported: a coverage option.at_least below 1"),
}
BUILT = {
    "built_weight": ("built = new(total - 1, 1)", "a negative coverage option.weight"),
    "built_least": ("built = new(1, total)", "unsupported: a coverage option.at_least below 1"),
}


def cases():
    for place, null, handle in (("variable", "n", "good"), ("property", "h.g", "made.g")):
        for name, use in USES.items():
            yield f"null_{name}_{place}", use.format(h=null), NULL
        for name, use in WITHOUT.items():
            yield f"null_{name}_{place}", use.format(h=null), None
        for name, (use, error) in VALUES.items():
            yield f"{name}_{place}", use.format(h=handle), error
    for name, (use, error) in BUILT.items():
        yield name, use, error


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kirimasim", type=lambda p: str(Path(p).resolve()))
    exe = ap.parse_args().kirimasim
    bad, count = [], 0
    with tempfile.TemporaryDirectory() as folder:
        def run(*args):
            return subprocess.run([exe, *args], cwd=folder, capture_output=True, text=True,
                                  timeout=120, check=False)
        for name, statement, error in cases():
            text = DESIGN % statement
            (Path(folder) / "x.sv").write_text(text)
            line = text[:text.index("    " + statement)].count("\n") + 1
            (Path(folder) / "x.sir").write_text(run("--dump-sir=1", "x.sv").stdout)
            for tier in ("vm", "native"):
                for model in ("x.sv", "--load-sir=x.sir"):
                    ran = run(f"--tier={tier}", model)
                    count += 1
                    reported = [m for m in ran.stderr.splitlines()
                                if "info:" not in m and "note:" not in m]
                    if error is None:
                        holds = (ran.returncode == 0 and not reported
                                 and ran.stdout == "before\nafter\n")
                    else:
                        # An option of the declaration has the position of the
                        # construction or its own.
                        at = "" if name.startswith("built") else f"x.sv:{line}"
                        holds = (ran.returncode == 2 and ran.stdout == "before\n"
                                 and len(reported) == 1 and error in reported[0]
                                 and at in reported[0] and "[top @ 0ns]" in reported[0]
                                 and "internal" not in reported[0])
                    if not holds:
                        bad.append(f"{name} {tier} {model}: exit code {ran.returncode}, "
                                   f"{ran.stdout.splitlines()} {reported}")
    for line in bad:
        print(line[:300], file=sys.stderr)
    print(f"run-time errors of covergroups: {count} runs, {len(bad)} failed")
    return int(bool(bad))


if __name__ == "__main__":
    sys.exit(main())
