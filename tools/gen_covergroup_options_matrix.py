#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the sampling-event, argument and instance-option matrix of IEEE 1800-2023 19.3-19.9.

Each case puts one covergroup in a container (a module or a class), samples it
through one form of event, with or without a constructor argument, and runs
the same stimulus: item options written after the construction, a point
stopped and started again, and a cross whose weight is cleared. The oracle
below counts the bins from the stimulus.
"""
import argparse
from itertools import product
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "covergroup_options_"

# How the container delivers one sampling event, and the clocking event.
EVENTS = {
    "explicit": ("", "g.sample();"),
    "posedge": (" @(posedge clk)", "clk = 1; clk = 0;"),
    "anyedge": (" @(clk)", "clk = !clk;"),
    "named": (" @(ev)", "-> ev;"),
    "list": (" @(posedge clk or ev)",
             "if (n % 2) -> ev; else begin clk = 1; clk = 0; end n++;"),
}
# The values sampled, and the operations between them.
STIMULUS = [("fire", 0), ("fire", 1), ("show",), ("at_least", 2), ("show",), ("fire", 1),
            ("show",), ("stop",), ("fire", 2), ("start",), ("fire", 3), ("show",),
            ("cross_weight", 0), ("show",)]


def oracle(low):
    """The lines that the stimulus prints, for value bins low..3 of p."""
    p_bins = list(range(low, 4))
    q_bins = [0, 1]
    p, q = {v: 0 for v in p_bins}, {b: 0 for b in q_bins}
    x = {(v, b): 0 for v in p_bins for b in q_bins}
    at_least = {"p": 1, "q": 1, "x": 1}
    weight = {"p": 1, "q": low + 1, "x": 1}
    stopped = False
    lines = []

    def score(counts, item):
        covered = sum(1 for c in counts.values() if c >= at_least[item])
        return covered, len(counts), 100.0 * covered / len(counts)

    for step in STIMULUS:
        if step[0] == "fire":
            value = step[1]
            # A stopped point is not sampled, and a cross counts only when
            # each of its points samples.
            if value in p:
                p[value] += 1
            if not stopped:
                q[value & 1] += 1
                if value in p:
                    x[(value, value & 1)] += 1
        elif step[0] == "show":
            scores = [score(p, "p"), score(q, "q"), score(x, "x")]
            total, weights = 0.0, 0
            for item, s in zip(("p", "q", "x"), scores):
                total += weight[item] * s[2]
                weights += weight[item]
            group = total / weights
            lines.append(" ".join(f"{c}/{t}" for c, t, _ in scores) + f" {group:.2f}")
        elif step[0] == "at_least":
            at_least["p"] = step[1]
        elif step[0] == "stop":
            stopped = True
        elif step[0] == "start":
            stopped = False
        elif step[0] == "cross_weight":
            weight["x"] = step[1]
    lines.append("first")
    return "\n".join(lines) + "\n"


def design(container, event, argument):
    clocking, trigger = EVENTS[event]
    formal = "(int lo)" if argument else ""
    low = "lo" if argument else "0"
    weight = "lo + 1" if argument else "1"
    actual = "(1)" if argument else ""
    # An embedded covergroup is itself the variable of its class (19.4).
    group = "g" if container == "class" else "cg"
    variable = "" if container == "class" else "  cg g;\n"
    statements = []
    for step in STIMULUS:
        if step[0] == "fire":
            statements.append(f"fire({step[1]});")
        elif step[0] == "show":
            statements.append("show();")
        elif step[0] == "at_least":
            statements.append(f"g.p.option.at_least = {step[1]};")
        elif step[0] == "stop":
            statements.append("g.q.stop();")
        elif step[0] == "start":
            statements.append("g.q.start();")
        elif step[0] == "cross_weight":
            statements.append(f"g.x.option.weight = {step[1]};")
    statements.append('g.set_inst_name("first");')
    statements.append('$display("%s", g.option.name);')
    body = f"""  bit clk;
  event ev;
  bit [1:0] d;
  int n;
  covergroup {group}{formal}{clocking};
    p: coverpoint d {{ bins b[] = {{[{low}:3]}}; }}
    q: coverpoint d[0] {{ option.weight = {weight}; bins z = {{0}}; bins o = {{1}}; }}
    x: cross p, q;
  endgroup
{variable}  task fire(bit [1:0] v);
    d = v;
    {trigger}
  endtask
  task show();
    int pc, pt, qc, qt, xc, xt;
    real r;
    r = g.p.get_inst_coverage(pc, pt);
    r = g.q.get_inst_coverage(qc, qt);
    r = g.x.get_inst_coverage(xc, xt);
    $display("%0d/%0d %0d/%0d %0d/%0d %.2f", pc, pt, qc, qt, xc, xt, g.get_inst_coverage());
  endtask
  task run();
""" + "".join(f"    {s}\n" for s in statements) + "  endtask\n"
    if container == "class":
        return (f"class box;\n{body}  function new(); g = new{actual}; endfunction\nendclass\n"
                "module top;\n  box b;\n  initial begin b = new; b.run(); end\nendmodule\n")
    return f"module top;\n{body}  initial begin g = new{actual}; run(); end\nendmodule\n"


def files():
    result = {}
    for container, event, argument in product(("module", "class"), EVENTS, (False, True)):
        name = f"{PREFIX}{container}_{event}_{'argument' if argument else 'plain'}"
        header = ["/*", f":name: {name}",
                  f":description: a covergroup of a {container} sampled by its {event} event"
                  f"{' with a constructor argument' if argument else ''}, with instance options"
                  " written after the construction and a point stopped",
                  ":tags: proc coverage", ":type: simulation",
                  ":lrm: 1800-2023 19.3 19.5 19.6 19.7 19.8 19.9",
                  ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
                  ":generator: gen_covergroup_options_matrix.py@1", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/"]
        result[name + ".sv"] = "\n".join(header) + "\n" + design(container, event, argument)
        result[name + ".expected"] = oracle(1 if argument else 0)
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
