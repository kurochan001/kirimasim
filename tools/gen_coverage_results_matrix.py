#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the $get_coverage matrix of IEEE 1800-2023 19.9 and 19.11.

Each case declares two covergroups, puts each in one state (sampled to half
or not at all, never constructed, with no weighted item, or with a type
weight given in the declaration or written while the design runs), and reads
$get_coverage from one place: an initial block, a function, a static method
of a class or a final block. The oracle below computes the overall coverage
from the states as 19.11 and ASSERTION_COVERAGE_SPEC, "Results of P5.5",
define it: the mean of the type coverage of the declarations constructed,
weighted by their type weights, leaving out those with a zero denominator,
and 100 when nothing is left or every weight is 0.
"""
import argparse
from itertools import combinations_with_replacement, product
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "coverage_results_"

# Each state: the type weight the declaration gives, the samples (values of
# d, of which 0 and 1 are the two bins), whether it is constructed, whether
# its only point has option.weight 0, and a type weight written at run time.
STATES = {
    "half": dict(weight=None, samples=[0], built=True, unweighted=False, written=None),
    "none": dict(weight=None, samples=[], built=True, unweighted=False, written=None),
    "unbuilt": dict(weight=None, samples=[], built=False, unweighted=False, written=None),
    "unweighted": dict(weight=None, samples=[0], built=True, unweighted=True, written=None),
    "heavy": dict(weight=3, samples=[0], built=True, unweighted=False, written=None),
    "weightless": dict(weight=0, samples=[0, 1], built=True, unweighted=False, written=None),
    "rewritten": dict(weight=None, samples=[0], built=True, unweighted=False, written=2),
}
PLACES = ("initial", "function", "class", "final")


def overall(states):
    """$get_coverage after the states are set up (19.11)."""
    total, weights = 0.0, 0.0
    for state in states:
        s = STATES[state]
        # Not constructed, or a zero denominator: no part in either sum.
        if not s["built"] or s["unweighted"]:
            continue
        covered = len({v for v in s["samples"] if v in (0, 1)})
        percentage = 100.0 * covered / 2
        weight = s["written"] if s["written"] is not None else (
            s["weight"] if s["weight"] is not None else 1)
        total += weight * percentage
        weights += weight
    return 100.0 if weights == 0 else total / weights


def design(states, place):
    names = ("ca", "cb")
    lines = ["module top;", "  bit [1:0] d;"]
    for name, state in zip(names, states):
        s = STATES[state]
        lines.append(f"  covergroup {name};")
        if s["weight"] is not None:
            lines.append(f"    type_option.weight = {s['weight']};")
        lines.append("    p: coverpoint d { bins lo = {0}; bins hi = {1}; }")
        lines.append("  endgroup")
        lines.append(f"  {name} {name}_h;")
    if place == "function":
        lines.append("  function real overall();")
        lines.append("    return $get_coverage();")
        lines.append("  endfunction")
        read = "overall()"
    elif place == "class":
        lines.append("  class probe;")
        lines.append("    static function real read();")
        lines.append("      return $get_coverage();")
        lines.append("    endfunction")
        lines.append("  endclass")
        read = "probe::read()"
    else:
        read = "$get_coverage()"
    lines.append("  initial begin")
    # No instance yet: 100 (19.11).
    lines.append(f'    $display("%.2f", {read});')
    for name, state in zip(names, states):
        s = STATES[state]
        if not s["built"]:
            continue
        lines.append(f"    {name}_h = new;")
        if s["unweighted"]:
            lines.append(f"    {name}_h.p.option.weight = 0;")
        for value in s["samples"]:
            lines.append(f"    d = {value};")
            lines.append(f"    {name}_h.sample();")
        if s["written"] is not None:
            lines.append(f"    {name}::type_option.weight = {s['written']};")
    if place != "final":
        lines.append(f'    $display("%.2f", {read});')
    lines.append("  end")
    if place == "final":
        lines.append(f'  final $display("%.2f", {read});')
    lines.append("endmodule")
    return "\n".join(lines) + "\n"


def files():
    result = {}
    for states, place in product(combinations_with_replacement(STATES, 2), PLACES):
        name = f"{PREFIX}{states[0]}_{states[1]}_{place}"
        where = {"initial": "an initial block", "function": "a function",
                 "class": "a static method of a class", "final": "a final block"}[place]
        header = ["/*", f":name: {name}",
                  f":description: $get_coverage read from {where} over two covergroups, "
                  f"one {states[0]} and one {states[1]}",
                  ":tags: proc coverage", ":type: simulation", ":lrm: 1800-2023 19.7.1 19.9 19.11",
                  ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
                  ":generator: gen_coverage_results_matrix.py@1", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/"]
        result[name + ".sv"] = "\n".join(header) + "\n" + design(states, place)
        result[name + ".expected"] = f"{100.0:.2f}\n{overall(states):.2f}\n"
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
