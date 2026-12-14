#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of soft constraint priorities (1800-2023 18.5.13.1;
RANDOMIZE_SPEC.md, "Soft constraints"; TEST_SUITE.md).

  tools/gen_soft_priority_matrix.py           # writes the files
  tools/gen_soft_priority_matrix.py --check   # exit 1 if a file differs

The rules: of two soft constraints that cannot both hold, the one of
higher priority holds. A later item of a block, a later block of a class
and the block of a later prototype rank higher; a derived class's above
its base classes'; the inline set's above the class's; a container's above
all that its rand handles hold; of the objects a container holds, the one
of a later handle (a later element of an array of handles) above an
earlier one, and an object held by several handles in the place of the
latest; a later foreach iteration above an earlier one. Three rules are
this document's, as the standard does not settle them (UNSPECIFIED_BEHAVIOR
K9): a held object ranks with all it holds in turn, so the objects held
by a later handle rank above an earlier handle's object; the handles of a
class chain count in declaration order from the base class; and the
elements of an array of handles count in index order.

Every place ties the soft constraints to one variable v with hard
constraints, so only the highest that is not excluded can hold. Each test
randomizes once per place in the expected order, each time excluding the
values that ranked above with an inline hard constraint, so the printed
values are the whole order, highest first: the oracle is the rule, not
kirimasim's choices. All are simulation tests in tests/suite/proc/.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "soft_priority_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

LEAF = ["class leaf;", "  rand bit [3:0] v;", "  int pref;",
        "  constraint s { soft v == pref; }",
        "  function new(int p = 0); pref = p; endfunction", "endclass"]
# A leaf of a derived class: its own block ranks above the base's.
DLEAF = ["class dleaf extends leaf;", "  constraint d { soft v == pref + 4; }",
         "  function new(int p = 0); super.new(p); endfunction", "endclass"]


def holder(name, fields, constraints, new_body, base=None):
    head = f"class {name}" + (f" extends {base}" if base else "") + ";"
    lines = [head] + [f"  {f}" for f in fields] + [f"  {c}" for c in constraints]
    lines += ["  function new();"] + ([f"    super.new();"] if base else [])
    lines += [f"    {s}" for s in new_body] + ["  endfunction", "endclass"]
    return lines


# Each place: a description, the classes, the call (with {} items added
# to the exclusions, or None), and the values highest first.
def places():
    tie3 = "constraint t { a.v == v; b.v == v; c.v == v; }"
    tie2 = "constraint t { a.v == v; b.v == v; }"
    yield ("handles", "the object of a later handle ranks above an earlier one's",
           LEAF + holder("top_t", ["rand bit [3:0] v;", "rand leaf a, b, c;"], [tie3],
                         ["a = new(1); b = new(2); c = new(3);"]), None, [3, 2, 1])
    yield ("alias", "an object held by two handles takes the later handle's place",
           LEAF + holder("top_t", ["rand bit [3:0] v;", "rand leaf a, b, c;"], [tie3],
                         ["a = new(1); b = new(2); c = a;"]), None, [1, 2])
    # A member of an element cannot be constrained yet: each element ties
    # its v to the container's through a box all of them hold.
    yield ("array", "the object of a later element of an array of handles ranks higher",
           ["class box;", "  rand bit [3:0] x;", "endclass", "class leaf;", "  rand bit [3:0] v;",
            "  rand box bx;", "  int pref;", "  constraint t { bx.x == v; }",
            "  constraint s { soft v == pref; }",
            "  function new(int p, box b); pref = p; bx = b; endfunction", "endclass"]
           + holder("top_t", ["rand bit [3:0] v;", "rand box bx;", "rand leaf a[3];"],
                    ["constraint t { bx.x == v; }"],
                    ["bx = new;", "foreach (a[i]) a[i] = new(i + 1, bx);"]), None, [3, 2, 1])
    yield ("container", "a container's soft constraints rank above all it holds",
           LEAF + holder("top_t", ["rand bit [3:0] v;", "rand leaf a, b;"],
                         [tie2, "constraint s { soft v == 9; }"],
                         ["a = new(1); b = new(2);"]), None, [9, 2, 1])
    yield ("held_derived", "a held object of a derived class ranks below its container",
           LEAF + DLEAF + holder("top_t", ["rand bit [3:0] v;", "rand leaf a;"],
                                 ["constraint t { a.v == v; }", "constraint s { soft v == 9; }"],
                                 ["dleaf d = new(1);", "a = d;"]), None, [9, 5, 1])
    mid = ["class mid;", "  rand bit [3:0] v;", "  rand leaf q;", "  int pref;",
           "  constraint t { q.v == v; }", "  constraint s { soft v == pref; }",
           "  function new(int p); pref = p; q = new(p + 1); endfunction", "endclass"]
    yield ("nested", "a held object ranks with all it holds, above an earlier handle's",
           LEAF + mid + holder("top_t", ["rand bit [3:0] v;", "rand mid r, p;"],
                               ["constraint t { r.v == v; p.v == v; }"],
                               ["r = new(1); p = new(3);"]), None, [3, 4, 1, 2])
    yield ("chain_handles", "a derived class's handle counts after its base class's",
           LEAF + holder("base_t", ["rand bit [3:0] v;", "rand leaf a;"],
                         ["constraint t { a.v == v; }"], ["a = new(1);"])
           + holder("top_t", ["rand leaf b;"], ["constraint u { b.v == v; }"],
                    ["b = new(2);"], base="base_t"), None, [2, 1])
    yield ("foreach", "a later foreach iteration ranks above an earlier one",
           holder("top_t", ["rand bit [3:0] v;", "int p[3] = '{4, 5, 6};"],
                  ["constraint e { foreach (p[i]) soft v == p[i]; }"], []), None, [6, 5, 4])
    yield ("foreach_held", "the iterations of a later handle's object rank above an earlier one's",
           ["class leaf;", "  rand bit [3:0] v;", "  int p[2];",
            "  constraint s { foreach (p[i]) soft v == p[i]; }",
            "  function new(int a, int b); p[0] = a; p[1] = b; endfunction", "endclass"]
           + holder("top_t", ["rand bit [3:0] v;", "rand leaf a, b;"], [tie2],
                    ["a = new(1, 2); b = new(3, 4);"]), None, [4, 3, 2, 1])
    yield ("foreach_inline", "inline foreach iterations rank above the class's, the later higher",
           holder("top_t", ["rand bit [3:0] v;", "int p[3] = '{4, 5, 6};"],
                  ["constraint s { soft v == 9; }"], []),
           "foreach (p[i]) soft v == p[i];", [6, 5, 4, 9])
    yield ("item_after_foreach", "an item after a foreach ranks above its iterations",
           holder("top_t", ["rand bit [3:0] v;", "int p[3] = '{4, 5, 6};"],
                  ["constraint e { foreach (p[i]) soft v == p[i]; soft v == 7; }"], []),
           None, [7, 6, 5, 4])
    yield ("item_before_foreach", "the iterations of a later foreach rank above an earlier item",
           holder("top_t", ["rand bit [3:0] v;", "int p[3] = '{4, 5, 6};"],
                  ["constraint e { soft v == 7; foreach (p[i]) soft v == p[i]; }"], []),
           None, [6, 5, 4, 7])
    yield ("blocks", "a later block ranks above an earlier one, a later item above an earlier",
           holder("top_t", ["rand bit [3:0] v;"],
                  ["constraint e { soft v == 1; soft v == 2; }", "constraint f { soft v == 3; }"],
                  []), None, [3, 2, 1])
    yield ("prototypes", "an extern block ranks by its prototype, not its body",
           ["class top_t;", "  rand bit [3:0] v;", "  extern constraint e;",
            "  extern constraint f;", "  function new(); endfunction", "endclass",
            "constraint top_t::f { soft v == 2; }", "constraint top_t::e { soft v == 1; }"],
           None, [2, 1])
    yield ("derived", "a derived class's soft constraints rank above its base class's",
           holder("base_t", ["rand bit [3:0] v;"], ["constraint e { soft v == 1; soft v == 2; }"],
                  [])
           + holder("top_t", [], ["constraint d { soft v == 3; }"], [], base="base_t"),
           None, [3, 2, 1])


def files():
    out = {}
    for key, description, classes, inline, order in places():
        name = PREFIX + key
        head = ["/*", f":name: {name}",
                f":description: {description} (soft constraint priority)",
                ":tags: proc class random", ":type: simulation", ":lrm: 1800-2023 18.5.13 18.5.13.1",
                ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
                f":generator: gen_soft_priority_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{name}.expected", "*/",
                "// Generated by tools/gen_soft_priority_matrix.py; change the generator, not "
                "this file."]
        body = ["module top;", "  top_t o = new;", "  initial begin", "    int ok;"]
        for k in range(len(order)):
            items = [f"v != {value};" for value in order[:k]]
            if inline:
                items.insert(0, inline)
            call = "o.randomize()" + (" with { " + " ".join(items) + " }" if items else "")
            body += [f"    ok = {call};", '    $display("%0d %0d", ok, o.v);']
        body += ["  end", "endmodule"]
        out[f"{name}.sv"] = "\n".join(head + classes + body) + "\n"
        out[f"{name}.expected"] = "".join(f"1 {value}\n" for value in order)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(OUT / name)
        if not args.check:
            (OUT / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
