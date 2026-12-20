#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of fixed-size arrays as arguments of class methods
(8.6, 8.7, 8.20, 13.5; SIR_SPEC.md 8).

  tools/gen_method_array_argument_matrix.py           # writes the files
  tools/gen_method_array_argument_matrix.py --check   # exit 1 if a file differs

The rule: the arguments of a method are passed like those of any other
subroutine. An input array is copied to the formal at the call, an output or
inout array is copied back at the return, element by element from the left
bounds, and a ref array is the variable itself.

The parts:
- callee: the kind of the method x the direction of the argument x the
  lifetime of the variable passed;
- element: the element type x the shape x the kind of the method;
- actual: what is passed x the direction;
- place: the code that holds the call.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "proc"
PREFIX = "method_array_argument_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1


def pattern(values):
    """What %p prints for an array, whose elements may be arrays."""
    return "'{" + ", ".join(pattern(v) if isinstance(v, list) else str(v) for v in values) + "}"


class Design:
    def __init__(self, name, title):
        self.name, self.title = name, title
        self.before, self.decls, self.code, self.expected = [], [], [], []
        self.fourstate = False

    def show(self, label, value, expected):
        self.code.append(f'$display("{label}: %p", {value});')
        self.expected.append(f"{label}: {pattern(expected)}")

    def body(self):
        return [*self.before, "module top;", *(f"  {d}" for d in self.decls), "  initial begin",
                *(f"    {c}" for c in self.code), "  end", "endmodule"]


# --- The kinds of methods ---------------------------------------------------------

# Every method adds 10 to the elements it gets and 20 to those it gives.
def bodies(prefix="", add=0):
    return [
        f"{prefix}function void give(input row_t x, output row_t y);",
        f"  foreach (x[i]) seen[i] = x[i];", "  x[0] = 99;",
        f"  foreach (y[i]) y[i] = seen[i] + {20 + add};",
        "endfunction",
        f"{prefix}function void change(inout row_t x);",
        f"  foreach (x[i]) x[i] += {10 + add};",
        "endfunction",
        f"{prefix}function void share(ref row_t x, const ref row_t y);",
        f"  foreach (x[i]) x[i] = y[i] + {30 + add};",
        "endfunction",
    ]


def tasks(prefix="", wait="", add=0):
    lines = []
    for line in bodies(prefix, add):
        line = line.replace("function void", "task").replace("endfunction", "endtask")
        lines.append(line.replace("  foreach (x[i]) ", f" {wait} foreach (x[i]) "))
    return lines


# name, the lines of the class `box`, the lines of a class `kid` or None, the
# object, what the methods add to the numbers above.
CALLEES = [
    ("function", bodies(), None, "o", 0),
    ("virtual_function", bodies("virtual "), None, "o", 0),
    ("override", bodies("virtual "), bodies("virtual ", 100), "o", 100),
    ("inherited", bodies(), [], "k", 0),
    ("task", tasks(), None, "o", 0),
    ("waiting_task", tasks("", " #1;"), None, "o", 0),
    ("virtual_task", tasks("virtual ", " #1;"), None, "o", 0),
    ("override_task", tasks("virtual ", " #1;"), tasks("virtual ", " #1;", 100), "o", 100),
    ("static_function", bodies("static "), None, "o", 0),
    ("scoped_function", bodies("static "), None, "box::", 0),
]


def callees():
    for name, box, kid, receiver, add in CALLEES:
        d = Design(f"callee_{name}", f"array arguments of a method: {name.replace('_', ' ')}")
        static = "static " if name in ("static_function", "scoped_function") else ""
        d.decls += ["typedef int row_t [3];", "class box;", f"  {static}row_t seen;",
                    *(f"  {line}" for line in box), "endclass"]
        if kid is not None:
            d.decls += ["class kid extends box;", *(f"  {line}" for line in kid), "endclass"]
            d.decls += ["kid k = new;"]
        if name.startswith("override"):
            d.decls += ["box o = k;"]
        else:
            d.decls += ["box o = new;"]
        d.decls += ["row_t sa, sb;"]
        d.code += ["automatic row_t aa, ab;"]
        call = receiver if receiver.endswith("::") else receiver + "."
        seen = "o.seen" if receiver == "o" else call + "seen"
        for life, a, b in (("static", "sa", "sb"), ("automatic", "aa", "ab")):
            one, two = [1, 2, 3], [4, 5, 6]
            d.code += [f"{a} = {pattern(one)}; {b} = {pattern(two)};", f"{call}give({a}, {b});"]
            d.show(f"{life} input", a, one)
            d.code.append(f'$display("{life} seen: %0d %0d", {seen}[0], {seen}[2]);')
            d.expected.append(f"{life} seen: 1 3")
            d.show(f"{life} output", b, [v + 20 + add for v in one])
            d.code += [f"{a} = {pattern(one)}; {call}change({a});"]
            d.show(f"{life} inout", a, [v + 10 + add for v in one])
            # The same variable, read before it is written.
            d.code += [f"{a} = {pattern(two)}; {call}give({a}, {a});"]
            d.show(f"{life} both", a, [v + 20 + add for v in two])
            d.code += [f"{a} = {pattern(one)}; {b} = {pattern(two)}; {call}share({a}, {b});"]
            d.show(f"{life} ref", a, [v + 30 + add for v in two])
        yield d


def constructors():
    d = Design("callee_constructor", "array arguments of constructors, and of super.new")
    d.decls += ["typedef int row_t [3];", "class box;", "  int sum;",
                "  function new(row_t x, output row_t y);",
                "    foreach (x[i]) begin sum += x[i]; y[i] = x[i] * 2; end", "  endfunction",
                "endclass", "class kid extends box;", "  row_t unused;",
                "  function new(row_t x, output row_t y, input int more);", "    super.new(x, y);",
                "    sum += more;", "  endfunction", "endclass", "class def;", "  int sum;",
                "  function new(row_t x = '{7, 8, 9});", "    foreach (x[i]) sum += x[i];",
                "  endfunction", "endclass", "box o; kid k; def f;",
                "row_t sa = '{1, 2, 3}, sb;"]
    d.code += ["automatic row_t aa = '{4, 5, 6};", "automatic row_t ab;"]
    for life, a, b, total in (("static", "sa", "sb", [1, 2, 3]),
                              ("automatic", "aa", "ab", [4, 5, 6])):
        for cls, var, args, extra in (("box", "o", f"{a}, {b}", 0),
                                      ("kid", "k", f"{a}, {b}, 100", 100)):
            d.code += [f"{b} = '{{0, 0, 0}}; {var} = new({args});",
                       f'$display("{life} {cls} sum: %0d", {var}.sum);']
            d.expected.append(f"{life} {cls} sum: {sum(total) + extra}")
            d.show(f"{life} {cls} output", b, [v * 2 for v in total])
        d.code += [f"f = new({a});", f'$display("{life} def sum: %0d", f.sum);']
        d.expected.append(f"{life} def sum: {sum(total)}")
    d.code += ["f = new;", '$display("default sum: %0d", f.sum);']
    d.expected.append("default sum: 24")
    yield d


# --- The element types and shapes ---------------------------------------------------

# name, the type, two values, as %p prints them if that differs.
ELEMENTS = [
    ("bit", "bit", ["1", "0"], None),
    ("byte", "byte", ["-5", "100"], None),
    ("int", "int", ["7", "-8"], None),
    ("logic", "logic [3:0]", ["4'b1x0z", "4'd9"], ["X", "9"]),
    ("word64", "bit [63:0]", ["64'd18446744073709551615", "64'd3"], ["18446744073709551615", "3"]),
    ("word65", "logic [64:0]", ["65'd18446744073709551616", "65'd5"],
     ["18446744073709551616", "5"]),
    ("word129", "bit [128:0]", ["129'd340282366920938463463374607431768211456", "129'd6"],
     ["340282366920938463463374607431768211456", "6"]),
    ("real", "real", ["1.5", "-2.25"], None),
    ("shortreal", "shortreal", ["0.5", "-4.0"], ["0.5", "-4"]),
    ("string", "string", ['"one"', '"two"'], None),
    ("enum", "e_t", ["A", "B"], None),
    ("packed", "p_t", ["'{a:4'd1, b:4'd2}", "'{a:4'd3, b:4'd4}"], ["'{a:1, b:2}", "'{a:3, b:4}"]),
]
# name, the dimensions, the sizes.
SHAPES = [("up", "[0:1]", [2]), ("down", "[2:0]", [3]), ("offset", "[-1:1]", [3]),
          ("two", "[2][1:0]", [2, 2]), ("three", "[2][1][3:1]", [2, 1, 3])]


def fill(values, sizes, start):
    """An array of the values in turn; what its end is has the next one."""
    if len(sizes) == 1:
        return [values[(start + i) % 2] for i in range(sizes[0])]
    step = 1
    for size in sizes[1:]:
        step *= size
    return [fill(values, sizes[1:], start + i * step) for i in range(sizes[0])]


def elements():
    for name, kind, values, shown in ELEMENTS:
        d = Design(f"element_{name}", f"array arguments of methods with elements of {kind}")
        d.fourstate = name in ("logic", "word65")
        if kind == "e_t":
            d.decls.append("typedef enum {A, B} e_t;")
        if kind == "p_t":
            d.decls.append("typedef struct packed {bit [3:0] a; bit [3:0] b;} p_t;")
        texts = shown or values
        for shape, dims, sizes in SHAPES:
            d.decls += [f"typedef {kind} {shape}_t {dims};", f"class {shape}_box;",
                        f"  function void copy({shape}_t x, output {shape}_t y); y = x;",
                        "  endfunction",
                        f"  virtual task swap(inout {shape}_t x, y);",
                        f"    {shape}_t t; t = x; x = y; y = t;", "  endtask", "endclass",
                        f"{shape}_box {shape}_o = new;", f"{shape}_t {shape}_a, {shape}_b;"]
            a, b = f"{shape}_a", f"{shape}_b"
            d.code += [f"{a} = {pattern(fill(values, sizes, 0))};", f"{shape}_o.copy({a}, {b});"]
            d.show(f"{shape} copy", b, fill(texts, sizes, 0))
            d.code += [f"{a} = {pattern(fill(values, sizes, 1))};", f"{shape}_o.swap({a}, {b});"]
            d.show(f"{shape} swap a", a, fill(texts, sizes, 0))
            d.show(f"{shape} swap b", b, fill(texts, sizes, 1))
        yield d


# --- What is passed ------------------------------------------------------------------

BOX = ["class box;", "  int sum;", "  function void take(pkg::row_t x);",
       "    sum = 0; foreach (x[i]) sum = sum * 10 + x[i];", "  endfunction",
       "  virtual function void give(output pkg::row_t y);", "    y = '{7, 8, 9};",
       "  endfunction", "  virtual task change(inout pkg::row_t x);",
       "    foreach (x[i]) x[i] += 1;", "  endtask", "endclass"]

# name, the declarations, the lines before the call, the actual; whether it is
# a variable, the whole variable and what it holds elsewhere.
ACTUALS = [
    ("module_variable", ["pkg::row_t v;"], [], "v", True),
    ("package_variable", [], [], "pkg::v", True),
    ("interface_variable", ["bus b();"], [], "b.v", True),
    ("instance_variable", ["leaf u();"], [], "u.v", True),
    ("static_local", [], [], "v", True),
    ("automatic_local", [], [], "v", True),
    ("first_of_array", ["pkg::row_t v [2];"], [], "v[0]", True),
    ("last_of_array", ["pkg::row_t v [3:1];"], [], "v[1]", True),
    ("variable_index", ["pkg::row_t v [2] = '{'{1, 2, 3}, '{4, 5, 6}};", "int n = 1;"], [],
     "v[n]", False),
    ("of_cube", ["pkg::row_t v [2][3];"], [], "v[1][2]", True),
    ("slice", ["int v [0:5];"], [], "v[2:4]", True),
    ("structure_member", ["typedef struct {int a; pkg::row_t r; int b;} s_t;", "s_t v;"], [],
     "v.r", True),
    ("function_value", [], [], "pkg::make(4)", False),
    ("pattern", [], [], "'{4, 5, 6}", False),
    ("typed_pattern", [], [], "pkg::row_t'{4, 5, 6}", False),
    ("conditional", ["pkg::row_t v, w;", "bit c = 1;"], ["w = '{0, 0, 0};"], "c ? v : w", False),
    ("parameter", ["localparam pkg::row_t V = '{4, 5, 6};"], [], "V", False),
]


def actuals():
    for name, decls, before, actual, variable in ACTUALS:
        d = Design(f"actual_{name}", f"an array argument of methods: {name.replace('_', ' ')}")
        d.before += ["package pkg;", "  typedef int row_t [3];", "  row_t v;",
                     "  function automatic row_t make(int n);",
                     "    foreach (make[i]) make[i] = n + i;", "  endfunction", "endpackage"]
        if name == "interface_variable":
            d.before += ["interface bus;", "  pkg::row_t v;", "endinterface"]
        if name == "instance_variable":
            d.before += ["module leaf;", "  pkg::row_t v;", "endmodule"]
        d.decls += [*BOX, "box o = new;", *decls]
        if name == "static_local":
            d.code.append("static pkg::row_t v;")
        if name == "automatic_local":
            d.code.append("automatic pkg::row_t v;")
        if name == "conditional":
            d.code.append("v = '{4, 5, 6};")
        d.code += before
        if variable:
            d.code.append(f"{actual} = '{{4, 5, 6}};")
        d.code += [f"o.take({actual});", '$display("input: %0d", o.sum);']
        d.expected.append("input: 456")
        if variable:
            d.code.append(f"o.change({actual});")
            d.show("inout", actual, [5, 6, 7])
            d.code.append(f"o.give({actual});")
            d.show("output", actual, [7, 8, 9])
            whole = {"first_of_array": ("v", [[7, 8, 9], [0] * 3]),
                     "last_of_array": ("v", [[0] * 3, [0] * 3, [7, 8, 9]]),
                     "of_cube": ("v", [[[0] * 3] * 3, [[0] * 3, [0] * 3, [7, 8, 9]]]),
                     "slice": ("v", [0, 0, 7, 8, 9, 0])}.get(name)
            if whole:
                d.show("whole", *whole)
            if name == "structure_member":
                d.code.append('$display("around: %0d %0d", v.a, v.b);')
                d.expected.append("around: 0 0")
        yield d


# --- The code that holds the call -------------------------------------------------------

CALL = ["v = '{1, 2, 3};", "o.take(v);", "o.change(v);", "w = v;", "o.give(v);",
        '$display("%0d %p %p", o.sum, w, v);']
PLACES = ["initial", "always", "final", "fork_branch", "static_task", "automatic_task",
          "function", "class_method", "package_function", "interface_task", "program",
          "generate", "clocked"]


def places():
    for name in PLACES:
        d = Design(f"place_{name}", f"calls of methods with array arguments: {name}")
        d.before += ["package pkg;", "  typedef int row_t [3];",
                     *(f"  {line.replace('pkg::', '')}" for line in BOX), "  box o = new;",
                     "  row_t v, w;"]
        package = name == "package_function"
        if package:
            # A function calls no task (13.4), so it leaves `change` out.
            d.before += ["  function void run();", *(f"    {c}" for c in CALL if "change" not in c),
                         "  endfunction"]
        d.before.append("endpackage")
        inside = [f"    {c}" for c in CALL]
        function = [c for c in inside if "change" not in c]
        changed = [2, 3, 4]
        lines = {
            "initial": ["  initial begin", *inside, "  end"],
            "always": ["  bit c;", "  always @(posedge c) begin", *inside, "  end",
                       "  initial #1 c = 1;"],
            "clocked": ["  bit c;", "  always_ff @(posedge c) begin", *function, "  end",
                        "  initial #1 c = 1;"],
            "final": ["  final begin", *function, "  end"],
            "fork_branch": ["  initial fork", "    begin", *inside, "    end", "    #1;", "  join"],
            "static_task": ["  task run();", *inside, "  endtask", "  initial run();"],
            "automatic_task": ["  task automatic run();", *inside, "  endtask",
                               "  initial run();"],
            "function": ["  function void run();", *function, "  endfunction", "  initial run();"],
            "class_method": ["  class user;", "    task run();", *inside, "    endtask",
                             "  endclass", "  user u = new;", "  initial u.run();"],
            "package_function": ["  initial run();"],
            "interface_task": ["  bus b();", "  initial b.run();"],
            "program": ["  main m();"],
            "generate": ["  if (1) begin : g", "    initial begin", *inside, "    end", "  end"],
        }[name]
        if name in ("function", "package_function", "final", "clocked"):
            changed = [1, 2, 3]
        extra = []
        if name == "interface_task":
            extra = ["interface bus;", "  import pkg::*;", "  task run();", *inside, "  endtask",
                     "endinterface"]
        if name == "program":
            extra = ["program main;", "  import pkg::*;", "  initial begin", *inside, "  end",
                     "endprogram"]
        d.lines = [*d.before, *extra, "module top;", "  import pkg::*;", *lines, "endmodule"]
        d.body = lambda d=d: d.lines
        d.expected.append(f"123 {pattern(changed)} {pattern([7, 8, 9])}")
        yield d


def files():
    out = {}
    for part in (callees, constructors, elements, actuals, places):
        for d in part():
            test = PREFIX + d.name
            assert f"{test}.sv" not in out, test
            out[f"{test}.sv"] = "\n".join([
                "/*", f":name: {test}", f":description: {d.title}", ":tags: proc arguments",
                ":type: simulation", ":lrm: 1800-2023 8.6 8.7 8.20 13.5", ":oracle: spec",
                ":spec_check: ai", f":fourstate: {'yes' if d.fourstate else 'no'}",
                ":nondeterministic: no",
                f":generator: gen_method_array_argument_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{test}.expected", "*/",
                "// Generated by tools/gen_method_array_argument_matrix.py; change the generator, "
                "not this file.", *d.body()]) + "\n"
            out[f"{test}.expected"] = "\n".join(d.expected) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")}
    if args.check:
        wrong = sorted(n for n, text in wanted.items()
                       if not (SUITE / n).exists() or (SUITE / n).read_text() != text)
        wrong += sorted(present - set(wanted))
        for name in wrong:
            print(f"{name}: differs from what the generator writes", file=sys.stderr)
        return 1 if wrong else 0
    for name in present - set(wanted):
        (SUITE / name).unlink()
    for name, text in wanted.items():
        (SUITE / name).write_text(text)
    print(f"{len(wanted)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
