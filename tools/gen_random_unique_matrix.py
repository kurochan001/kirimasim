#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate pairwise uniqueness tests for class and inline constraints (18.5.4)."""
import argparse
from itertools import combinations
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "random_unique_"
VERSION = 2


def shapes():
    """Fields, constraints, setup and a separate observation of the result."""
    scalar = "rand bit [1:0] a, b, c;"
    yield "scalar", scalar, "unique {a, b, c};", [], ["o.a", "o.b", "o.c"], []
    yield "disabled", scalar, "unique {a, b, c};", [
        "o.b = 1;", "o.b.rand_mode(0);", "o.c = 2;", "o.c.rand_mode(0);",
    ], ["o.a", "o.b", "o.c"], ["o.b == 1", "o.c == 2"]
    for name, dim, indices, excluded in (("ascending", "[-3:0]", [-3, -2, -1], 0),
                                         ("descending", "[2:-1]", [2, 1, 0], -1)):
        first, last = indices[0], indices[-1]
        # The excluded element is forced to equal the first element in the slice.
        fields = f"rand bit [1:0] a{dim};"
        rule = f"unique {{a[{first}:{last}]}}; a[{excluded}] == a[{first}];"
        yield name, fields, rule, [], [f"o.a[{i}]" for i in indices], [
            f"o.a[{excluded}] == o.a[{first}]"]
    for name, dim in (("dynamic", "[]"), ("queue", "[$]")):
        fields = f"rand bit [1:0] a{dim}; rand bit [1:0] b;"
        for size in (0, 1, 3):
            yield f"{name}_{size}", fields, f"a.size() == {size}; unique {{a, b}};", [], [
                f"o.a[{i}]" for i in range(size)] + ["o.b"], [f"o.a.size() == {size}"]


def program(fields, rule, setup, checks, inline, succeeds=True):
    class_rule = "" if inline else f"  constraint distinct_values {{ {rule} }}\n"
    call = "o.randomize()" + (f" with {{ {rule} }}" if inline else "")
    setup_lines = "".join(f"    {stmt}\n" for stmt in setup)
    checks = [f"({call}) == {int(succeeds)}", *checks]
    check_lines = "".join(f"      if (!({expr})) ok = 0;\n" for expr in checks)
    return (f"class sample;\n  {fields}\n{class_rule}endclass\n"
            "module top;\n  sample o = new;\n  initial begin\n    static bit ok = 1;\n"
            f"{setup_lines}    repeat (8) begin\n{check_lines}    end\n"
            '    $display("%0d", ok);\n  end\nendmodule\n')


def designs():
    for inline in (False, True):
        place = "inline" if inline else "block"
        for name, fields, rule, setup, values, checks in shapes():
            independent = [f"{a} != {b}" for a, b in combinations(values, 2)]
            yield f"{name}_{place}", program(fields, rule, setup, checks + independent, inline)
        yield f"overlap_{place}", program(
            "rand bit [1:0] a[3];", "unique {a[0:1], a[1:2]};", ["o.a[1] = 2;"],
            ["o.a[1] == 2"], inline, succeeds=False)
        yield f"insufficient_{place}", program(
            "rand bit a, b, c;", "unique {a, b, c};", ["o.a = 1;"],
            ["o.a == 1", "o.b == 0", "o.c == 0"], inline, succeeds=False)
        yield f"guard_{place}", program(
            "rand bit a, b; bit enabled;", "enabled -> unique {a, b}; a == b;", [],
            ["o.a == o.b"], inline)


def files():
    result = {}
    for case, body in designs():
        name = PREFIX + case
        header = ["/*", f":name: {name}", f":description: Integral uniqueness {case.replace('_', ' ')}",
                  ":tags: proc class random", ":type: simulation", ":lrm: 1800-2023 18.5.4 18.6.3",
                  ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
                  f":generator: gen_random_unique_matrix.py@{VERSION}", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/"]
        result[name + ".sv"] = "\n".join(header) + "\n" + body
        result[name + ".expected"] = "1\n"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    check = parser.parse_args().check
    wanted = files()
    stale = {p.name for p in OUT.glob(PREFIX + "*")} - wanted.keys()
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            if check:
                stale.add(name)
            else:
                path.write_text(text)
    for name in sorted(stale):
        if check:
            print("out of date:", name)
        else:
            (OUT / name).unlink()
    return int(check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
