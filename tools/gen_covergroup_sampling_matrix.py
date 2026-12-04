#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate per-instance sampling cases for IEEE 1800-2023 clauses 19.3, 19.5 and 19.7."""
import argparse
from itertools import product
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "covergroup_sampling_"


def design(scope, trigger, kind):
    positive = trigger != "negedge"
    idle, active = ("0", "1") if positive else ("1", "0")
    event = "" if trigger == "explicit" else f" @({trigger} clk)"
    declarations = f"""  {kind} clk, gate;
  {kind} signed [2:0] datum;
  covergroup measure{event};
    option.per_instance = 1;
    type_option.strobe = 0;
    band: coverpoint datum iff (gate) {{
      option.at_least = 2;
      bins negative = {{[-4:-1]}};
      bins zero = {{0}};
      bins positive = {{[1:3]}};
    }}
  endgroup
"""
    group = "measure" if scope == "class" else "instance_group"
    # Every pair of delivered events uses a single simulation time. With a
    # four-state clock idle -> Z -> active is two edges of the same polarity.
    def pair(a, b):
        if trigger == "explicit":
            return f"datum = {a}; {group}.sample(); datum = {b}; {group}.sample();"
        if kind == "logic":
            return f"datum = {a}; clk = 1'bz; datum = {b}; clk = {active}; clk = {idle};"
        pulse = f"clk = {active}; clk = {idle};"
        return f"datum = {a}; {pulse} datum = {b}; {pulse}"

    snapshot = f'ratio = {group}.band.get_inst_coverage(hit, total); $display("%0d %0d", hit, total);'
    stimulus = [
        "int hit, total;", "real ratio;", "gate = 1;", pair(-3, 0), snapshot,
        pair(1, -1), snapshot, f"{group}.stop();", pair(0, 2), f"{group}.start();",
        "gate = " + ("1'bx;" if kind == "logic" else "0;"), pair(0, 2), snapshot,
        "gate = 1;", pair(0, "3'bx01" if kind == "logic" else -2), snapshot,
        pair(3, -4), snapshot,
    ]
    task = "  task exercise();\n" + "\n".join("    " + s for s in stimulus) + "\n  endtask\n"
    if scope == "class":
        return (f"class box;\n{declarations}  function new(); clk = {idle}; measure = new; endfunction\n"
                f"{task}endclass\nmodule top;\n  box instance_box;\n"
                "  initial begin instance_box = new; instance_box.exercise(); end\nendmodule\n")
    init = (f"  measure instance_group;\n{task}  initial begin\n"
            f"    clk = {idle}; instance_group = new; exercise();\n  end\n")
    if scope == "interface":
        return f"interface bus;\n{declarations}{init}endinterface\nmodule top; bus b(); endmodule\n"
    return f"module top;\n{declarations}{init}endmodule\n"


def files():
    result = {}
    for scope, trigger, kind in product(("module", "interface", "class"),
                                        ("explicit", "posedge", "negedge"), ("bit", "logic")):
        name = f"{PREFIX}{scope}_{trigger}_{kind}"
        header = ["/*", f":name: {name}", f":description: {trigger} covergroup samples in a {scope}",
                  ":tags: proc coverage", ":type: simulation", ":lrm: 1800-2023 19.3 19.5 19.7",
                  ":oracle: spec", ":spec_check: ai", f":fourstate: {'yes' if kind == 'logic' else 'no'}",
                  ":nondeterministic: no", ":generator: gen_covergroup_sampling_matrix.py@1",
                  ":top_module: top", f":expected_stdout: @{name}.expected", "*/"]
        result[name + ".sv"] = "\n".join(header) + "\n" + design(scope, trigger, kind)
        # Two hits cover each bin. The negative, zero and positive bins reach
        # their threshold at the second, fourth and fifth observation.
        result[name + ".expected"] = "0 3\n1 3\n1 3\n2 3\n3 3\n"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    check = parser.parse_args().check
    expected = files()
    stale = {p.name for p in OUT.glob(PREFIX + "*")} - expected.keys()
    for name, data in expected.items():
        path = OUT / name
        if not path.exists() or path.read_text() != data:
            if check:
                stale.add(name)
            else:
                path.write_text(data)
    for name in sorted(stale):
        if check:
            print("out of date:", name)
        else:
            (OUT / name).unlink()
    return int(check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
