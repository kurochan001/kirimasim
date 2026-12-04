#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate small independent traces for IEEE 1800-2023 16.5, 16.12 and 16.14."""
import argparse
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "concurrent_property_"
SHAPES = {"plain": "ack", "overlap": "req |-> ack",
          "chain": "req |-> valid |-> ack", "next": "req |=> ack"}
# req, valid, ack, reset in Active, reset after the clock's NBA, reset pulse after Observed
TRACE = [(0, 1, 0, 0, 0, False), (1, 1, 0, 0, 1, False),
         (1, 1, 1, 0, 0, False), (1, 0, 0, 0, 0, True),
         (0, 1, 1, 0, 0, False), (1, 1, 1, 1, 0, False),
         (0, 1, 0, 0, 0, False), (1, 0, 1, 0, 0, True),
         (0, 1, 1, 0, 0, False), ("x", 1, "z", 0, 0, False),
         (1, "z", "x", 0, 0, False), (1, 1, 1, 0, 0, False)]


def design(name, shape, guarded, domain):
    disable = " disable iff (rst)" if guarded else ""
    prop = f"@(posedge clk){disable} {SHAPES[shape]}"
    lines = ["module top;", "  bit clk, rst, observed_reset;", "  int live_data;",
             f"  {domain} req, valid, ack;", "  int passes, failures, covers, sum;",
             "  always @(posedge clk) rst <= observed_reset;",
             f"  a: assert property ({prop}) begin passes++; sum += live_data; end",
             "    else failures++;", f"  c: cover property ({prop}) covers++;",
             "  initial begin"]
    answers = []
    passes = fails = action_sum = 0
    pending = False
    for i, (req, valid, ack, reset, after_nba, pulse) in enumerate(TRACE, 1):
        def literal(value):
            return "1'b" + str(value)

        lines += [f"    req = {literal(req)}; valid = {literal(valid)}; ack = {literal(ack)};",
                  f"    rst = {reset}; observed_reset = {after_nba}; live_data = 0;",
                  f"    #2 clk = 1; live_data = {i}; ack = ~ack;"]
        # The reset in Active can cancel a waiting consequent even when the
        # NBA deasserts it before Observed. The concurrent operands use the
        # values set before this time slot. Reactive reads the new live_data.
        if guarded and reset:
            pending = False
        completed = []
        if guarded and after_nba:
            pending = False
        else:
            if pending:
                completed.append(ack == 1)
            pending = False
            if shape == "plain":
                completed.append(ack == 1)
            elif req != 1 or (shape == "chain" and valid != 1):
                completed.append(True)
            elif shape == "next":
                pending = True
            else:
                completed.append(ack == 1)
        passes += completed.count(True)
        fails += completed.count(False)
        action_sum += completed.count(True) * i
        lines += ['    #1 $display("%0d %0d %0d %0d", passes, failures, covers, sum);', "    clk = 0;"]
        if pulse:
            lines.append("    rst = 1; rst = 0;")
            if guarded:
                pending = False
        answers.append(f"{passes} {fails} {passes} {action_sum}")
    lines += ["  end", "endmodule"]
    header = ["/*", f":name: {name}", f":description: {shape} concurrent property attempts and actions",
              ":tags: proc assert", ":type: simulation", ":lrm: 1800-2023 16.5.1 16.12.7 16.14",
              ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
              ":generator: gen_concurrent_property_matrix.py@1", ":top_module: top",
              f":expected_stdout: @{name}.expected", "*/"]
    return "\n".join(header + lines) + "\n", "\n".join(answers) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    files = {}
    for shape in SHAPES:
        for guarded in (False, True):
            for domain in ("bit", "logic"):
                name = PREFIX + shape + ("_disable_" if guarded else "_enabled_") + domain
                source, answer = design(name, shape, guarded, domain)
                files[name + ".sv"] = source
                files[name + ".expected"] = answer
    stale = {f.name for f in OUT.glob(PREFIX + "*")} - files.keys()
    for name, text in files.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            if args.check:
                stale.add(name)
            else:
                path.write_text(text)
    for name in sorted(stale):
        if args.check:
            print("out of date:", name)
        else:
            (OUT / name).unlink()
    return int(args.check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
