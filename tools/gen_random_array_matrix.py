#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate the random array and foreach matrix (IEEE 1800-2023 18.4, 18.5.7.1)."""
import argparse
from itertools import product
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
VERSION = 2
PREFIX = "random_array_"


def source(kind, sized, rule, caller):
    dim = {"fixed": "[1:-1]", "dynamic": "[]", "queue": "[$]"}[kind]
    fixed = kind == "fixed"
    first = "1" if fixed else "0"
    previous = "i+1" if fixed else "i-1"
    setup = {
        "fixed": "",
        "dynamic": "o.a = new[3];",
        "queue": "repeat (3) o.a.push_back(0);",
    }[kind]
    size = "$size(o.a)" if fixed else "o.a.size()"
    lines = ["class entry;", "  int value;", "endclass", "class packet;",
             f"  rand bit [2:0] a {dim};", "  entry refs[$];", "  constraint c {"]
    if sized:
        lines.append("    a.size() == 4;")
    if rule == "range":
        lines.append("    foreach (a[i]) a[i] inside {[2:5]};")
        check = "o.a[i] inside {[2:5]}"
    elif rule == "neighbors":
        lines.append(f"    foreach (a[i]) if (i != {first}) a[i] != a[{previous}];")
        check = f"i == {first} || o.a[i] != o.a[{previous}]"
    else:
        index = "1-i" if fixed else "i"
        if rule == "state":
            lines.append(f"    foreach (refs[i]) a[{index}] == refs[i].value;")
        else:
            lines.append(f"    foreach (a[i]) a[i] == refs[{index}].value;")
        check = f"o.a[i] == o.refs[{index}].value"
    lines += ["  }", "  function int draw(); return randomize(); endfunction", "endclass",
              "class child extends packet;", "endclass", "module top;", "  child o = new;",
              "  packet base;", "  initial begin", "    bit ok;", "    entry e;", "    base = o;"]
    if setup:
        lines.append("    " + setup)
    n = 4 if sized else 3
    if rule in ("state", "indexed_state"):
        lines += [f"    for (int k=0; k<{n}; k++) begin", "      e = new;",
                  "      e.value = k+1;", "      o.refs.push_back(e);", "    end"]
        if rule == "indexed_state":
            lines.append("    o.refs.push_back(null);")
    call = {"base": "base.randomize()", "method": "o.draw()", "inline": "o.randomize() with { foreach (a[j]) a[j] < 8; }"}[caller]
    lines += [f"    ok = {call};", f"    ok &= {size} == {n};",
              f"    foreach (o.a[i]) ok &= ({check});", '    $display("%0d", ok);',
              "  end", "endmodule"]
    return lines


def handles(kind, sized):
    dim = {"fixed": "[4:3]", "dynamic": "[]", "queue": "[$]"}[kind]
    init = {"fixed": "o.a[4] = e;", "dynamic": "o.a = new[2]; o.a[0] = e;",
            "queue": "o.a.push_back(e); o.a.push_back(null);"}[kind]
    first = 4 if kind == "fixed" else 0
    last = 3 if kind == "fixed" or sized else 1
    lines = ["class entry;", "  rand bit [2:0] v;", "  bit before_hook, after_hook;",
             "  constraint c { v == 5; }",
             "  function void pre_randomize(); before_hook = 1; endfunction",
             "  function void post_randomize(); after_hook = 1; endfunction", "endclass",
             "class packet;", f"  rand entry a {dim};"]
    if sized:
        lines.append("  constraint c { a.size() == 4; }")
    return lines + ["endclass", "module top;", "  packet o = new;", "  entry e = new;",
                    "  initial begin", "    bit ok;", f"    {init}", "    ok = o.randomize();",
                    f"    ok &= o.a[{first}] == e && o.a[{last}] == null;",
                    "    ok &= e.v == 5 && e.before_hook && e.after_hook;",
                    '    $display("%0d", ok);', "  end", "endmodule"]


def distribution():
    # 3000 trials with p=0.1. Six binomial standard deviations around 300.
    return """class packet;
  rand bit a[];
  rand bit witness;
  constraint c {
    a.size() inside {[1:10]};
    witness -> a.size() == 1;
    foreach (a[i]) a[i] == 1;
  }
endclass
module top;
  packet o = new;
  initial begin
    int counts[11];
    bit ok;
    ok = 1;
    repeat (3000) begin
      ok &= o.randomize();
      counts[o.a.size()]++;
      foreach (o.a[i]) ok &= o.a[i];
    end
    for (int i=1; i<=10; i++) ok &= counts[i] inside {[202:398]};
    $display("%0d", ok);
  end
endmodule""".splitlines()


def inline_indexed_receiver(kind, related):
    dimension = {"fixed": "[4:2]", "dynamic": "[]", "queue": "[$]"}[kind]
    first, second = (4, 3) if kind == "fixed" else (0, 1)
    target = "packet" if related else "entry"
    lines = [] if related else ["class entry;", "  bit [2:0] x;", "endclass"]
    lines += ["class packet;", f"  {target} refs{dimension};",
              "  rand bit [2:0] x;", "  rand bit [2:0] selected[2];", "endclass",
              "module top;", "  packet o = new;", f"  {target} first_ref;",
              f"  {target} other = new;", "  initial begin", "    bit ok;"]
    if related:
        lines += ["    first_ref = o;", "    o.x = 0;"]
    else:
        lines += ["    first_ref = new;", "    first_ref.x = 3;"]
    lines.append("    other.x = 6;")
    if kind == "queue":
        lines += ["    o.refs.push_back(first_ref);", "    o.refs.push_back(other);",
                  "    o.refs.push_back(null);"]
    else:
        if kind == "dynamic":
            lines.append("    o.refs = new[3];")
        lines += [f"    o.refs[{first}] = first_ref;", f"    o.refs[{second}] = other;"]
    lines += ["    ok = o.randomize() with {", "      selected[0] == 3;",
              "      selected[1] == 6;", "      foreach (refs[i]) {",
              f"        if (i == {first}) selected[0] == refs[i].x;",
              f"        if (i == {second}) selected[1] == refs[i].x;", "      }", "    };"]
    if related:
        lines.append("    ok &= o.x == 3;")
    return lines + ['    $display("%0d", ok && other.x == 6);', "  end", "endmodule"]


def files():
    cases = {"size_distribution": distribution()}
    # Size choice precedes element constraints. A failed second phase
    # preserves the old size and every element (18.5.7.1, 18.6.3).
    cases["second_phase_rollback"] = """class packet;
  rand bit [1:0] a[];
  rand bit mark;
  constraint c { a.size() == 4; foreach (a[i]) a[i] > 3; mark == 0; }
endclass
module top;
  packet o = new;
  initial begin
    int result;
    o.mark = 1;
    o.a = new[2];
    o.a[0] = 3;
    o.a[1] = 2;
    result = o.randomize();
    $display("%0d", result == 0 && o.mark && o.a.size() == 2 && o.a[0] == 3 && o.a[1] == 2);
  end
endmodule""".splitlines()
    cases["inline_state_handles"] = """class entry;
  bit [2:0] x;
endclass
class packet;
  entry refs[$];
  rand bit [2:0] a[2];
endclass
module top;
  packet o = new;
  entry e = new;
  initial begin
    bit ok;
    e.x = 3;
    o.refs.push_back(e);
    e = new;
    e.x = 6;
    o.refs.push_back(e);
    o.refs.push_back(null);
    ok = o.randomize() with { foreach (refs[i]) if (i < 2) a[i] == refs[i].x; };
    $display("%0d", ok && o.a[0] == 3 && o.a[1] == 6);
  end
endmodule""".splitlines()
    failures = {
        "unbounded": ("a.size() > 0;", "kirima-randomize-size"),
        "oversize_gap": ("a.size() inside {1, 2000000000};", "kirima-randomize-size"),
        "element_bounds": ("a.size() == 2; foreach (a[i]) a[i] == a[i-1];",
                           "outside its array"),
    }
    for name, (constraint, _) in failures.items():
        cases[name] = ["class packet;", "  rand bit a[];", f"  constraint c {{ {constraint} }}",
                       "endclass", "module top;", "  packet o = new;",
                       "  initial void'(o.randomize());", "endmodule"]
    for kind, sized in product(("fixed", "dynamic", "queue"), (False, True)):
        if kind == "fixed" and sized:
            continue
        suffix = "sized" if sized else "existing"
        cases[f"{kind}_{suffix}_handles"] = handles(kind, sized)
        for rule, caller in product(("range", "neighbors", "state", "indexed_state"), ("base", "method", "inline")):
            cases[f"{kind}_{suffix}_{rule}_{caller}"] = source(kind, sized, rule, caller)
    for kind, related in product(("fixed", "dynamic", "queue"), (False, True)):
        relation = "alias" if related else "state"
        cases[f"inline_indexed_{kind}_{relation}"] = inline_indexed_receiver(kind, related)
    result = {}
    for case, body in cases.items():
        name = PREFIX + case
        header = ["/*", f":name: {name}", f":description: Random array {case.replace('_', ' ')}",
                  ":tags: proc class random", ":type: simulation",
                  ":lrm: 1800-2023 18.4 18.5.7.1" + (" 18.7" if case.startswith("inline_indexed_") else ""),
                  ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
                  f":generator: gen_random_array_matrix.py@{VERSION}", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/"]
        if case in failures:
            # An index out of range in a constraint that no guard removes is
            # an evaluation error: randomize() reports it as $error is,
            # returns 0 and the run goes on (18.5.7.1, 18.5.12; approved
            # 2026-12-15, #211). Version 1 expected exit code 2 for it, too.
            exit = [] if case == "element_bounds" else [":expected_exit: 2"]
            header[-1:-1] = exit + [":expected_stderr_regex: " + failures[case][1]]
        result[name + ".sv"] = "\n".join(header + body) + "\n"
        result[name + ".expected"] = "" if case in failures else "1\n"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    wanted = files()
    stale = {p.name for p in OUT.glob(PREFIX + "*")} - wanted.keys()
    for name, data in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != data:
            if args.check:
                stale.add(name)
            else:
                path.write_text(data)
    for name in sorted(stale):
        if args.check:
            print("out of date:", name)
        else:
            (OUT / name).unlink()
    return int(args.check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
