#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate $countones constraint cases (IEEE 1800-2023 18.5, 18.7, 20.9)."""

import argparse
from itertools import product
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests" / "suite" / "proc"
PREFIX = "random_constraint_countones_"
VERSION = 2
OPERATORS = {"eq": "==", "ne": "!=", "lt": "<", "ge": ">="}


def source(width, comparison, combined, receiver, kind, inline):
    # Wide operands still count their high bits. Keep the random part small
    # enough for the exact solver so these cases also run without Z3.
    random_width = min(width, 8)
    padding = width - random_width
    high = (1 << (padding - 1)) | 3 if padding else 0
    target = high.bit_count() + (random_width + 1) // 2
    limit = target + {"eq": 0, "ne": -1, "lt": 1, "ge": 0}[comparison]
    operator = OPERATORS[comparison]
    fields = [f"  rand {kind} [{random_width - 1}:0] a;"]
    if combined:
        fields.append(f"  rand {kind} [{min(random_width, 4) - 1}:0] b;")
    prefixes = {"direct": "", "rand_handle": "child.", "alias": "alias_handle."}

    def argument(prefix):
        value = f"{prefix}a ^ {prefix}b" if combined else f"{prefix}a"
        return f"{{{padding}'h{high:x}, {value}}}" if padding else value

    prefix = prefixes[receiver]
    lines = []
    if receiver == "rand_handle":
        lines += ["class value_holder;", *fields, "endclass", "class packet;",
                  "  rand value_holder child;", "  function new(); child = new; endfunction"]
    else:
        lines += ["class packet;", *fields]
    constraints = [f"{prefix}a[0] == 1'b1;"]
    if combined:
        constraints += [f"{prefix}b[0] == 1'b0;"]
    constraints += [f"$countones({argument(prefix)}) {operator} {limit};"]
    if not inline:
        lines += ["  constraint count {", *("    " + line for line in constraints), "  }"]
    lines += ["endclass", "module top;", "  packet p = new;"]
    if receiver == "alias":
        lines += ["  packet alias_handle;"]
    lines += ["  initial begin", "    bit ok;", f"    {kind} [{width - 1}:0] value;",
              "    static int count = 0;"]
    if receiver == "alias":
        lines += ["    alias_handle = p;"]
    if inline:
        lines += ["    ok = p.randomize() with {", *("      " + line for line in constraints), "    };"]
    else:
        lines += ["    ok = p.randomize();"]
    runtime_prefix = "p.child." if receiver == "rand_handle" else "p."
    return lines + [f"    value = {argument(runtime_prefix)};",
                    "    foreach (value[i]) count += value[i] === 1'b1;",
                    f'    $display("%0d", ok && count {operator} {limit});', "  end", "endmodule"]


def files():
    outputs = {}

    def add(case, body, fourstate):
        name = PREFIX + case
        header = ["/*", f":name: {name}", f":description: Constraint countones {case.replace('_', ' ')}",
                  ":tags: proc class random", ":type: simulation", ":lrm: 1800-2023 18.5 18.7 20.9",
                  ":oracle: spec", ":spec_check: ai", f":fourstate: {'yes' if fourstate else 'no'}",
                  ":nondeterministic: no", f":generator: gen_constraint_function_matrix.py@{VERSION}",
                  ":top_module: top", f":expected_stdout: @{name}.expected"]
        outputs[name + ".sv"] = "\n".join([*header, "*/", *body]) + "\n"
        outputs[name + ".expected"] = "1\n"

    axes = product((1, 4, 8, 32, 64), OPERATORS, (False, True),
                   ("direct", "rand_handle", "alias"), ("bit", "logic"), (False, True))
    for width, comparison, combined, receiver, kind, inline in axes:
        if receiver == "alias" and not inline:
            continue
        case = f"{width}_{comparison}_{'xor' if combined else 'value'}_{receiver}_{kind}_{'inline' if inline else 'named'}"
        add(case, source(width, comparison, combined, receiver, kind, inline), kind == "logic")
    add("state_xz", """class packet;
  rand bit selected;
  logic [3:0] state = 4'b1xz1;
  constraint count { selected == ($countones(state) == 2); }
endclass
module top;
  packet p = new;
  initial begin
    bit ok;
    ok = p.randomize();
    $display("%0d", ok && p.selected);
  end
endmodule""".splitlines(), True)
    add("variable_call", """module top;
  bit [7:0] value;
  initial begin
    bit ok;
    ok = std::randomize(value) with { $countones(value) == 3; value[0] == 1; };
    $display("%0d", ok && $countones(value) == 3);
  end
endmodule""".splitlines(), False)
    add("foreach", """class packet;
  rand bit [3:0] value[2];
  constraint count { foreach (value[i]) $countones(value[i]) == i + 1; }
endclass
module top;
  packet p = new;
  initial begin
    bit ok;
    ok = p.randomize();
    $display("%0d", ok && $countones(p.value[0]) == 1 && $countones(p.value[1]) == 2);
  end
endmodule""".splitlines(), False)
    return outputs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    expected = files()
    stale = {path.name for path in OUT.glob(PREFIX + "*")} - expected.keys()
    for name, content in expected.items():
        path = OUT / name
        if not path.exists() or path.read_text() != content:
            if args.check:
                stale.add(name)
            else:
                path.write_text(content)
    for name in sorted(stale):
        if args.check:
            print("out of date:", name)
        else:
            (OUT / name).unlink()
    return int(args.check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
