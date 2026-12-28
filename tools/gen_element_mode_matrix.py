#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the modes of the elements of random arrays
(RANDOMIZE_SPEC.md, "Modes of elements"; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_element_mode_matrix.py           # writes the files
  tools/gen_element_mode_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 18.4, 18.8): an element of a random array is a random
variable with a mode of its own; rand_mode() of the array or of the object
sets the mode of every element; an element that is not active keeps its
value. The modes belong to the positions (UNSPECIFIED_BEHAVIOR.md K15). When randomize() or new[] gives the array another size, the elements
that stay keep their modes, and new ones are active. The size is random as
long as the array itself is active.

The axes: the array (fixed-size of one and two dimensions, dynamic, queue,
of randc values, of handles, member of a structure, of structures) x the
place of the call (through a handle, in a method, through a handle of a
derived class, through a handle in another object). Each design goes
through the same steps, and prints after each the modes and which elements
randomize() changed: every element is a mark before, and an active one is
not the mark afterwards. Further designs change the size, read inactive
elements in constraints, copy objects and use indices outside the array.
The expected values come from a model of the rules here. All are simulation
tests in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "element_mode_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

MARK = 5
# name: (types before the class, declaration, elements, what to make first,
#        the value of an element, groups of elements by the name of the group)
KINDS = {
    "fixed": ("", "rand bit [7:0] a[4];", [f"a[{i}]" for i in range(4)], "", "", {}),
    "descending": ("", "rand int a[5:2];", [f"a[{i}]" for i in (5, 4, 3, 2)], "", "", {}),
    "matrix": ("", "rand bit [69:0] a[2][3];",
               [f"a[{i}][{j}]" for i in range(2) for j in range(3)], "", "",
               {"a[1]": [3, 4, 5]}),
    "dynamic": ("", "rand bit signed [15:0] a[];", [f"a[{i}]" for i in range(4)],
                "a = new[4];", "", {}),
    "queue": ("", "rand bit [7:0] a[$];", [f"a[{i}]" for i in range(3)] + ["a[$]"],
              "a = '{0, 0, 0, 0};", "", {}),
    "cyclic": ("", "randc bit [2:0] a[4];", [f"a[{i}]" for i in range(4)], "", "", {}),
    "handles": ("class leaf; rand bit [7:0] v; constraint c { soft v != 5; } endclass",
                "rand leaf a[3];", [f"a[{i}]" for i in range(3)],
                "foreach (a[i]) a[i] = new;", ".v", {}),
    "handle_queue": ("class leaf; rand bit [7:0] v; constraint c { soft v != 5; } endclass",
                     "rand leaf a[$];", [f"a[{i}]" for i in range(3)],
                     "repeat (3) begin leaf l = new; a.push_back(l); end", ".v", {}),
    "member": ("typedef struct { rand bit [7:0] x; rand bit [7:0] v[3]; int z; } part_t;",
               "rand part_t a;", ["a.x"] + [f"a.v[{i}]" for i in range(3)], "", "",
               {"a.v": [1, 2, 3], "a": [0, 1, 2, 3]}),
    "structures": ("typedef struct { rand bit [7:0] x; int z; rand bit [7:0] y; } pair_t;",
                   "rand pair_t a[2];", ["a[0].x", "a[0].y", "a[1].x", "a[1].y"], "", "",
                   {"a[1]": [2, 3]}),
}
PLACES = ("handle", "method", "derived", "nested")
LRM = "1800-2023 18.4 18.8"


class Modes:
    """The rules: the mode of each element, and that of the array."""

    def __init__(self, count):
        self.array, self.elements = True, [True] * count
        self.beyond = []  # Those of positions after the last element.

    def all(self, on):
        self.array, self.elements, self.beyond = on, [on] * len(self.elements), []

    def some(self, positions, on):
        for at in positions:
            self.elements[at] = on

    def resize(self, kept, size):
        self.elements, self.beyond = self.elements[:kept] + [True] * (size - kept), []

    def statement(self, size):
        """Another statement gives the array a size (K15)."""
        known = self.elements + self.beyond
        self.elements = [known[at] if at < len(known) else self.array for at in range(size)]
        self.beyond = known[size:]

    def line(self):
        return "".join("1" if on else "0" for on in self.elements)


def soft(kind):
    """An active element is not the mark after randomize()."""
    return {
        "matrix": "foreach (a[i, j]) soft a[i][j] != 5;",
        "cyclic": "foreach (a[i]) !active[i] || a[i] != 5;",
        "handles": "", "handle_queue": "",
        "member": "soft a.x != 5; foreach (a.v[i]) soft a.v[i] != 5;",
        "structures": "foreach (a[i]) { soft a[i].x != 5; soft a[i].y != 5; }",
    }.get(kind, "foreach (a[i]) soft a[i] != 5;")


def matrix(kind, place):
    types, declaration, elements, make, value, groups = KINDS[kind]
    count = len(elements)
    modes, out = Modes(count), []
    owner = {"handle": "o.", "method": "", "derived": "d.", "nested": "n.o."}[place]
    lines = [types] if types else []
    lines += ["class item;", f"  {declaration}"]
    if kind == "cyclic":
        lines.append("  bit active[4];")
    if soft(kind):
        lines.append(f"  constraint c {{ {soft(kind)} }}")
    lines += [f"  function new; {make} endfunction" if make else "  function new; endfunction"]
    body = []

    def step(what, *calls):
        body.extend(calls)
        if kind == "cyclic":
            body.append(" ".join(f"{owner}active[{i}] = {owner}{e}.rand_mode();"
                                 for i, e in enumerate(elements)))
        body.append(" ".join(f"{owner}{e}{value} = {MARK};" for e in elements))
        call = f"{owner}randomize()" if owner else "this.randomize()"
        body.append(f"ok = {call};")
        shown = ", ".join(f"{owner}{e}.rand_mode()" for e in elements)
        changed = ", ".join(f"{owner}{e}{value} != {MARK}" for e in elements)
        ones = "%0d" * count
        body.append(f'$display("{what}: %0d {ones}", ok, {shown});')
        body.append(f'$display("  {"%b" * count}", {changed});')
        out.append(f"{what}: 1 {modes.line()}")
        out.append(f"  {modes.line()}")

    def element(at, on):
        modes.some([at], on)
        return f"{owner}{elements[at]}.rand_mode({int(on)});"

    def whole(on):
        modes.all(on)
        return f"{owner}a.rand_mode({int(on)});"

    step("new")
    step("one off", element(1, False))
    step("two off", element(count - 1, False))
    step("one on", element(1, True))
    step("all off", whole(False))
    step("first on", element(0, True))
    step("same again", element(0, True))
    for name, positions in groups.items():
        modes.some(positions, True)
        step(f"{name} on", f"{owner}{name}.rand_mode(1);")
        modes.some(positions, False)
        step(f"{name} off", f"{owner}{name}.rand_mode(0);")
    step("all on", whole(True))
    modes.all(False)
    step("object off", f"{owner}rand_mode(0);" if owner else "this.rand_mode(0);")
    step("last on", element(count - 1, True))
    modes.all(True)
    step("object on", f"{owner}rand_mode(1);" if owner else "this.rand_mode(1);")
    # The argument is a value of the run, and so is the index.
    modes.some([1], False)
    at = elements[1].replace("[1]", "[k]")
    step("by values", f"k = 1; {owner}{at}.rand_mode(k - 1);")
    indent = "    "
    if place == "method":
        lines.append("  function void run;")
        lines.append("    int ok, k;")
        lines += [indent + l for l in body]
        lines.append("  endfunction")
    lines.append("endclass")
    if place == "derived":
        lines.append("class more extends item; rand int other; endclass")
    if place == "nested":
        lines.append("class outer; item o = new; endclass")
    lines.append("module top;")
    made = {"handle": "item o = new;", "method": "item o = new;", "derived": "more d = new;",
            "nested": "outer n = new;"}[place]
    lines.append(f"  {made}")
    lines.append("  initial begin")
    if place == "method":
        lines.append("    o.run();")
    else:
        lines.append("    automatic int ok, k;")
        lines += [indent + l for l in body]
    lines += ["  end", "endmodule"]
    return lines, out


def sizes(kind):
    """new[] and randomize() change the size (18.4)."""
    dynamic = kind == "dynamic"
    modes, out, body = Modes(4), [], []
    lines = ["class item;", f"  rand bit [7:0] a[{'' if dynamic else '$:20'}];", "  int n = 4;",
             "  constraint s { a.size() == n; }",
             "  constraint c { foreach (a[i]) soft a[i] != 5; }",
             *(["  function void grow; a = new[a.size() + 1](this.a); endfunction"] if dynamic
               else []), "endclass", "module top;", "  item o = new;",
             *(["  bit [7:0] other[];"] if dynamic else []), "  task show(string what);",
             '    $write("%s: %0d ", what, o.a.size());',
             '    foreach (o.a[i]) $write("%0d", o.a[i].rand_mode());', '    $write(" ");',
             "    foreach (o.a[i]) o.a[i] = 5;", "  endtask", "  task go(string what);",
             '    show(what); $write("%0d %0d ", o.randomize(), o.a.size());',
             '    foreach (o.a[i]) $write("%0d", o.a[i].rand_mode());', '    $write(" ");',
             '    foreach (o.a[i]) $write("%b", o.a[i] != 5);', '    $display;', "  endtask",
             "  initial begin"]

    def go(what, n=None):
        old, before = len(modes.elements), modes.line()
        ok = n is None or n == old or modes.array
        if n is not None:
            body.append(f"o.n = {n};")
        body.append(f'go("{what}");')
        if ok and n is not None:
            modes.resize(min(old, n), n)
        now = modes.line()
        changed = now if ok else "0" * old
        out.append(f"{what}: {old} {before} {int(ok)} {len(now)} {now} {changed}")

    body.append("void'(o.randomize());")
    modes.some([1, 3], False)
    body.append("o.a[1].rand_mode(0); o.a[3].rand_mode(0);")
    go("two off", 4)
    go("grown", 6)
    go("shrunk", 3)
    go("grown again", 5)
    if dynamic:
        modes.resize(5, 7)
        body.append("o.a = new[7](o.a);")
        go("new[7](a)", 7)
        modes.resize(2, 2)
        body.append("o.a = new[2](o.a);")
        go("new[2](a)", 2)
        modes.some([0], False)
        body.append("o.a[0].rand_mode(0);")
        modes.resize(0, 4)
        body.append("o.a = new[4];")
        go("new[4]", 4)
        modes.some([0, 2], False)
        body.append("o.a[0].rand_mode(0); o.a[2].rand_mode(0);")
        modes.resize(0, 5)
        body.append("other = new[5]; o.a = new[5](other);")
        go("new[5](other)", 5)
        modes.some([0, 2], False)
        body.append("o.a[0].rand_mode(0); o.a[2].rand_mode(0);")
        modes.resize(5, 6)
        body.append("o.grow();")
        go("in a method", 6)
        modes.resize(4, 4)
        body.append("o.a = new[4](o.a);")
        go("four", 4)
        body.append("o.a = '{1, 2, 3, 4, 5, 6};")
        modes.statement(6)
        go("assigned", 6)
        modes.resize(4, 4)
        body.append("o.a = new[4](o.a);")
        go("four again", 4)
    else:
        modes.some([0], False)
        body.append("o.a[0].rand_mode(0); o.a.push_front(1);")
        modes.statement(6)
        go("push_front", 6)
        modes.some([5], False)
        body.append("o.a[$].rand_mode(0); void'(o.a.pop_back());")
        modes.statement(5)
        go("pop_back", 5)
        body.append("o.a.push_back(1);")
        modes.statement(6)
        go("push_back", 6)
        body.append("void'(o.a.pop_back());")
        modes.statement(5)
        go("larger again", 7)
    modes.all(False)
    body.append("o.a.rand_mode(0);")
    go("all off", len(modes.elements))
    if dynamic:
        modes.resize(4, 6)
        body.append("o.a = new[6](o.a); o.n = 6;")
        go("new[6](a)", 6)
    modes.some([2], True)
    body.append("o.a[2].rand_mode(1);")
    go("one on", len(modes.elements))
    go("not another size", 8)
    modes.all(True)
    body.append("o.a.rand_mode(1);")
    go("another size", 8)
    lines += ["    " + l for l in body] + ["  end", "endmodule"]
    return lines, out


STATE = """
typedef enum bit [3:0] {red = 3, green = 6} color_t;
class leaf; rand bit [7:0] v; endclass
class box;
  rand bit [7:0] a[4], d[];
  rand color_t e[2];
  rand int total;
  rand leaf h[2];
  constraint size { d.size() == 3; }
  constraint order { a[0] == a[1] + 1; a[1] < 200; }
  constraint sum { total == a.sum() with (int'(item)); }
  constraint both { foreach (d[i]) d[i] == (a[i] ^ 8'h55); }
  constraint far { h[0].v == a[3]; h[1].v == 7; }
  function new; foreach (h[i]) h[i] = new; endfunction
endclass
module top;
  box o = new, c;
  function bit holds(box p);
    automatic int s = 0;
    foreach (p.a[i]) s += p.a[i];
    return p.a[0] == p.a[1] + 1 && p.total == s && p.d.size() == 3 && p.d[0] == (p.a[0] ^ 8'h55) &&
           p.d[1] == (p.a[1] ^ 8'h55) && p.d[2] == (p.a[2] ^ 8'h55) && p.h[0].v == p.a[3];
  endfunction
  initial begin
    $display("%0d %0d", o.randomize(), holds(o));
    // An element that is not active is a value of the state.
    o.a[1].rand_mode(0); o.a[1] = 41;
    $display("%0d %0d %0d %0d", o.randomize(), holds(o), o.a[0], o.a[1]);
    o.d[2].rand_mode(0); o.d[2] = 8'h0f;
    $display("%0d %0d %h", o.randomize(), holds(o), o.a[2]);
    // One that cannot meet the constraints.
    o.a[0].rand_mode(0); o.a[0] = 3;
    $display("%0d %0d %0d", o.randomize(), o.a[0], o.a[1]);
    o.a[0] = 42;
    $display("%0d %0d", o.randomize(), holds(o));
    // A handle that is not active leaves its object as it is.
    o.h[0].rand_mode(0); o.h[0].v = 99;
    $display("%0d %0d %0d", o.randomize(), holds(o), o.a[3]);
    // One of an enumeration may have any value then.
    o.e[1].rand_mode(0); o.e[1] = color_t'(1);
    repeat (8) if (!o.randomize() || !(o.e[0] inside {red, green}) || o.e[1] != 1) $display("?");
    // A copy has the modes of the original, and then its own (8.12).
    c = new o;
    c.a[1].rand_mode(1); c.a[2].rand_mode(0);
    $display("%0d%0d%0d%0d %0d%0d%0d%0d", o.a[0].rand_mode(), o.a[1].rand_mode(),
             o.a[2].rand_mode(), o.a[3].rand_mode(), c.a[0].rand_mode(), c.a[1].rand_mode(),
             c.a[2].rand_mode(), c.a[3].rand_mode());
    // By name every element is random, and the modes stay (18.11).
    o.order.constraint_mode(0); o.sum.constraint_mode(0); o.both.constraint_mode(0);
    o.a[1] = 41;
    repeat (4) if (o.randomize(a) with { a[1] != 41; a[0] == 9; }) $write("%0d ", o.a[0]);
    $display("%0d %0d %0d", o.a[1] != 41, o.a[1].rand_mode(), o.a[0].rand_mode());
    // The other arrays of the class have modes of their own.
    o.d.rand_mode(0);
    $display("%0d %0d %0d", o.a[3].rand_mode(), o.d[0].rand_mode(), o.e[0].rand_mode());
  end
endmodule
"""
STATE_OUT = ["1 1", "1 1 42 41", "1 1 5a", "0 3 41", "1 1", "1 1 99", "0011 0101",
             "9 9 9 9 1 0 0", "1 0 1"]

OUTSIDE = """
class item;
  rand bit [7:0] a[4], q[$];
  function new; q = '{1, 2}; endfunction
endclass
module top;
  item o = new;
  int k = 4;
  logic [1:0] x;
  initial begin
    o.a[k].rand_mode(0);
    $display("%0d", o.a[k].rand_mode());
    o.q[k].rand_mode(0);
    $display("%0d", o.q[k].rand_mode());
    o.a[x].rand_mode(0);
    k = -1;
    o.q[k].rand_mode(0);
    foreach (o.a[i]) $write("%0d", o.a[i].rand_mode());
    foreach (o.q[i]) $write("%0d", o.q[i].rand_mode());
    $display;
  end
endmodule
"""


def header(name, description, extra=()):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class random",
            ":type: simulation", f":lrm: {LRM}", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no", ":issue: 461",
            f":generator: gen_element_mode_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", *extra, "*/",
            "// Generated by tools/gen_element_mode_matrix.py; change the generator, not this file."]


def files():
    out = {}

    def add(name, description, lines, expected, extra=()):
        name = PREFIX + name
        out[name + ".sv"] = "\n".join(header(name, description, extra) + lines) + "\n"
        out[name + ".expected"] = "\n".join(expected) + "\n"

    where = {"handle": "through a handle", "method": "in a method",
             "derived": "through a handle of a derived class", "nested": "through another object"}
    what = {"fixed": "a fixed-size array", "descending": "an array with a descending range",
            "matrix": "an array of two dimensions", "dynamic": "a dynamic array",
            "queue": "a queue", "cyclic": "an array of randc values",
            "handles": "an array of handles", "handle_queue": "a queue of handles",
            "member": "an array in a structure", "structures": "an array of structures"}
    for kind, place in itertools.product(KINDS, PLACES):
        add(f"{kind}_{place}", f"rand_mode of the elements of {what[kind]}, called {where[place]}",
            *matrix(kind, place))
    for kind in ("dynamic", "queue"):
        add(f"size_{kind}", f"the modes of the elements when {what[kind]} gets another size",
            *sizes(kind))
    add("state", "an element that is not active is a value of the state in constraints",
        STATE.strip().split("\n"), STATE_OUT)
    lines = OUTSIDE.strip().split("\n")
    name = f"{PREFIX}outside"
    text = header(name, "", [f":expected_stderr: @{name}.stderr"])
    errors = []
    for row, line in enumerate(text + lines, 1):
        if ".rand_mode(" not in line or "[i]" in line or line.startswith(":"):
            continue
        column = line.index("o.") + 1
        end = "gives 0" if "$display" in line else "is ignored"
        errors.append(f"{name}.sv:{row}:{column}: warning: rand_mode of an element that the array "
                      f"does not have {end}")
    add("outside", "rand_mode at an index outside the array warns", lines, ["0", "0", "111111"],
        [f":expected_stderr: @{name}.stderr"])
    out[f"{name}.stderr"] = "\n".join(errors) + "\n"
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
            print(f"differs: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    print(f"{len(wanted)} file(s) up to date" if not stale else f"{len(stale)} file(s) written")
    return 0


if __name__ == "__main__":
    sys.exit(main())
