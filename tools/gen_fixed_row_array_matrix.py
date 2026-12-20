#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of dynamic arrays whose elements are fixed-size arrays
(7.4.5, 7.5, 7.6, 10.10; 6.22.2; SIR_SPEC.md 5.8).

  tools/gen_fixed_row_array_matrix.py           # writes the files
  tools/gen_fixed_row_array_matrix.py --check   # exit 1 if a file differs

The rule: an array is assigned element by element, from the left, and an
element of such an array is a whole fixed-size array, a row. The target gets as
many rows as the source has. The bounds of a row may differ between the source
and the target; its elements then correspond by position. A fixed-size target
takes the rows of a dynamic array of the same size (7.6).

The parts:
- element: the type of the elements of a row x the number of them x the source;
- source: what gives the rows x the bounds of the rows of the target;
- use: where the assignment is x the same or other bounds of the rows;
- fixed: a fixed-size target x the source.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "fixed_row_array_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1


def rows(values):
    """An assignment pattern of rows."""
    return "'{" + ", ".join("'{" + ", ".join(str(v) for v in row) + "}" for row in values) + "}"


class Design:
    def __init__(self, name, title):
        self.name, self.title = name, title
        self.before, self.decls, self.code, self.expected = [], [], [], []
        self.fourstate = False
        self.error = self.reported = None

    def show(self, label, array, values, indices=("0", "1"), form="%0d"):
        """Prints the number of rows, then their elements, by their index."""
        fmt = " ".join([form] * len(indices))
        items = ", ".join(f"{array}[i][{k}]" for k in indices)
        self.code += [f'$write("{label}: %0d", {array}.size());',
                      f'foreach ({array}[i]) $write(" ({fmt})", {items});', "$display();"]
        shown = [" (" + " ".join(str(v) for v in row) + ")" for row in values]
        self.expected.append(f"{label}: {len(values)}" + "".join(shown))

    def say(self, label, value, expected, form="%0d"):
        self.code.append(f'$display("{label}: {form}", {value});')
        self.expected.append(f"{label}: {expected}")

    def body(self):
        return [*self.before, "module top;", *(f"  {d}" for d in self.decls), "  initial begin",
                *(f"    {c}" for c in self.code), "  end", "endmodule"]


# --- The elements of a row --------------------------------------------------------------

# name, the type, four values, as the format prints them if that differs, the format.
ELEMENTS = [
    ("bit", "bit", ["1", "0", "0", "1"], None, "%b"),
    ("byte", "byte", ["-1", "2", "127", "-128"], None, "%0d"),
    ("logic3", "logic [2:0]", ["3'b1x0", "3'bz01", "3'd7", "3'bxxx"], ["1x0", "z01", "111", "xxx"],
     "%b"),
    ("signed5", "logic signed [4:0]", ["-5'sd16", "5'sd15", "-5'sd1", "5'sd3"],
     ["-16", "15", "-1", "3"], "%0d"),
    ("integer", "integer", ["1", "'x", "-2", "'z"], ["1", "x", "-2", "z"], "%0d"),
    ("word33", "bit [32:0]", ["33'h1_0000_0001", "33'd2", "33'h1_ffff_ffff", "33'd0"],
     ["100000001", "2", "1ffffffff", "0"], "%0h"),
    ("word64", "bit signed [63:0]", ["-64'sd1", "64'sd2", "-64'sd3", "64'sh7fffffffffffffff"],
     ["-1", "2", "-3", "9223372036854775807"], "%0d"),
    ("word65", "logic [64:0]", ["65'h1_0000_0000_0000_0000", "65'd1", "65'h1_0000_0000_0000_000x",
                               "65'd3"],
     ["10000000000000000", "1", "1000000000000000x", "3"], "%0h"),
    ("enum", "e_t", ["A", "B", "B", "A"], ["3", "5", "5", "3"], "%0d"),
    ("packed", "p_t", ["8'h12", "8'h34", "8'h56", "8'h78"], ["12", "34", "56", "78"], "%h"),
]


def elements():
    for name, kind, values, shown, form in ELEMENTS:
        d = Design(f"element_{name}", f"rows with elements of {kind}")
        d.fourstate = name in ("logic3", "integer", "word65")
        if kind == "e_t":
            d.decls.append("typedef enum bit [2:0] {A = 3, B = 5} e_t;")
        if kind == "p_t":
            d.decls.append("typedef struct packed {bit [3:0] h; bit [3:0] l;} p_t;")
        texts = shown or values
        for width in (1, 2, 3):
            def part(source, width=width):
                return [[source[(r + k) % 4] for k in range(width)] for r in range(3)]
            indices = [str(k) for k in range(width)]
            d.decls += [f"{kind} f{width} [3][{width}];", f"{kind} d{width} [][{width}];",
                        f"{kind} e{width} [][{width}];"]
            d.code += [f"f{width} = {rows(part(values))};", f"d{width} = f{width};"]
            d.show(f"array of {width}", f"d{width}", part(texts), indices, form)
            d.code.append(f"e{width} = {rows(part(values)[::-1])};")
            d.show(f"pattern of {width}", f"e{width}", part(texts)[::-1], indices, form)
            d.code.append(f"d{width} = {{e{width}, f{width}[1]}};")
            d.show(f"items of {width}", f"d{width}", part(texts)[::-1] + [part(texts)[1]], indices,
                   form)
        yield d


# --- What gives the rows ------------------------------------------------------------------

# name, the expression, its rows.
SOURCES = [
    ("fixed", "f", [[1, 2], [3, 4]]),
    ("fixed_down", "g", [[1, 2], [3, 4]]),
    ("fixed_offset", "h", [[1, 2], [3, 4]]),
    ("slice", "t[1:2]", [[3, 4], [5, 6]]),
    ("row_of_cube", "c[1]", [[5, 6], [7, 8]]),
    ("function_fixed", "make(3)", [[3, 4], [5, 6]]),
    ("conditional", "n ? f : g", [[1, 2], [3, 4]]),
    ("pattern", "'{'{1, 2}, '{3, 4}, '{5, 6}}", [[1, 2], [3, 4], [5, 6]]),
    ("pattern_of_rows", "'{r, t[0], '{8, 9}}", [[7, 8], [1, 2], [8, 9]]),
    ("pattern_replicated", "'{3{r}}", [[7, 8]] * 3),
    ("typed_pattern", "d_t'{r, '{3, 4}}", [[7, 8], [3, 4]]),
    ("cast", "d_t'(f)", [[1, 2], [3, 4]]),
    ("dynamic", "s", [[1, 2], [3, 4], [5, 6]]),
    ("function_dynamic", "grow(3)", [[0, 0], [1, 10], [2, 20]]),
    ("conditional_dynamic", "n ? s : e", [[1, 2], [3, 4], [5, 6]]),
    ("conditional_unknown", "u ? s : s", [[1, 2], [3, 4], [5, 6]]),
    ("new", "new[2]", [[0, 0], [0, 0]]),
    ("new_from_fixed", "new[3](f)", [[1, 2], [3, 4], [0, 0]]),
    ("new_from_dynamic", "new[2](s)", [[1, 2], [3, 4]]),
    ("empty_concatenation", "{}", []),
    ("empty_dynamic", "e", []),
    ("items_rows", "{r, t[2]}", [[7, 8], [5, 6]]),
    ("items_arrays", "{f, r, g}", [[1, 2], [3, 4], [7, 8], [1, 2], [3, 4]]),
    ("items_dynamic", "{s, r, e, s}", [[1, 2], [3, 4], [5, 6], [7, 8], [1, 2], [3, 4], [5, 6]]),
    ("items_slices", "{t[1:2], s[0:1]}", [[3, 4], [5, 6], [1, 2], [3, 4]]),
    ("items_pattern", "{r_t'{8, 9}, f}", [[8, 9], [1, 2], [3, 4]]),
    ("itself", "{d, r, d}", [[9, 9], [7, 8], [9, 9]]),
]


def prepare(d):
    d.decls += ["typedef byte r_t [2];", "typedef byte d_t [][2];", "typedef byte f_t [2][2];",
                "byte f [2][2] = '{'{1, 2}, '{3, 4}};", "byte g [1:0][1:0] = '{'{1, 2}, '{3, 4}};",
                "byte h [-1:0][5:6] = '{'{1, 2}, '{3, 4}};",
                "byte t [3][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};",
                "byte c [2][2][2] = '{'{'{1, 2}, '{3, 4}}, '{'{5, 6}, '{7, 8}}};",
                "r_t r = '{7, 8};", "int n = 1;", "logic u = 'x;", "d_t s, e;",
                "function automatic f_t make(int from);",
                "  foreach (make[i, j]) make[i][j] = from + 2 * i + j;", "endfunction",
                "function automatic d_t grow(int size);", "  grow = new[size];",
                "  foreach (grow[i, j]) grow[i][j] = j ? 10 * i : i;", "endfunction"]


# name, the bounds of the rows of the target, its indices from the left.
BOUNDS = [("same", "[2]", ("0", "1")), ("down", "[1:0]", ("1", "0")),
          ("offset", "[-3:-2]", ("-3", "-2"))]


def sources():
    for name, text, values in SOURCES:
        d = Design(f"source_{name}", f"rows from {name.replace('_', ' ')}")
        prepare(d)
        d.code.append("s = t;")
        for bound, dims, indices in BOUNDS:
            expression = f"{{d_{bound}, r, d_{bound}}}" if name == "itself" else text
            d.decls.append(f"byte d_{bound} []{dims};")
            d.code += [f"d_{bound} = '{{'{{9, 9}}}};", f"d_{bound} = {expression};"]
            d.show(bound, f"d_{bound}", values, indices)
        yield d


# --- Where the assignment is --------------------------------------------------------------

W = [[1, 2], [3, 4]]


def uses():
    for other in (False, True):
        kind = "other" if other else "same"
        dims, at = ("[1:0]", ("1", "0")) if other else ("[2]", ("0", "1"))

        def design(name, title, kind=kind, dims=dims, start=True):
            d = Design(f"use_{name}_{kind}", f"rows with the {kind} bounds: {title}")
            d.decls += ["typedef byte s_t [][2];", f"typedef byte o_t []{dims};",
                        "byte f [2][2] = '{'{1, 2}, '{3, 4}};", "s_t s;", "o_t o;"]
            if start:
                d.code.append("s = f;")
            return d

        d = design("assignments", "assignment statements and declarations")
        d.decls.append("s_t k = '{'{1, 2}, '{3, 4}};")
        d.code.append("o = s;")
        d.show("blocking", "o", W, at)
        d.code += ["o = '{}; o <= s; #1;"]
        d.show("nonblocking", "o", W, at)
        d.code += ["o = '{}; o <= f; #1;"]
        d.show("nonblocking array", "o", W, at)
        d.code += ["o = '{}; o = #1 s;"]
        d.show("delayed", "o", W, at)
        d.code += ["begin automatic o_t first = k;"]
        d.show("initial value", "first", W, at)
        d.code += ["end", "o = s; s[0][0] = 9;"]
        d.show("copied", "o", W, at)
        yield d

        d = design("arguments", "arguments and returned values")
        d.decls += ["function automatic int total(input o_t x);",
                    "  foreach (x[i]) total = total * 100 + "
                    f"x[i][{at[0]}] * 10 + x[i][{at[1]}];", "endfunction",
                    "function int fixed_total(input o_t x);",
                    "  fixed_total = 0; foreach (x[i]) fixed_total = fixed_total * 100 + "
                    f"x[i][{at[0]}] * 10 + x[i][{at[1]}];", "endfunction",
                    "function automatic void give(output o_t x); x = '{'{5, 6}}; endfunction",
                    f"function automatic void change(inout o_t x); x[1][{at[0]}] = 7; endfunction",
                    f"function automatic void share(ref o_t x); x[0][{at[1]}] = 8; endfunction",
                    "function automatic o_t back(); return s; endfunction",
                    "task automatic wait_for(input o_t x, output o_t y); #1 y = x; endtask",
                    "class box;", "  function int total(o_t x);",
                    "    total = 0; foreach (x[i]) total = total * 100 + "
                    f"x[i][{at[0]}] * 10 + x[i][{at[1]}];", "  endfunction", "endclass",
                    "box b = new;"]
        d.say("input", "total(s)", 1234)
        d.say("static input", "fixed_total(s)", 1234)
        d.say("array input", "total(f)", 1234)
        d.say("method input", "b.total(s)", 1234)
        d.say("items input", "total({s[0:0], s})", 121234)
        d.code.append("o = back();")
        d.show("returned", "o", W, at)
        d.code.append("change(s);")
        d.show("inout", "s", [[1, 2], [7, 4]])
        d.code.append("share(s);")
        d.show("ref", "s", [[1, 8], [7, 4]])
        d.code.append("o = '{}; wait_for(s, o);")
        d.show("task", "o", [[1, 8], [7, 4]], at)
        d.code.append("give(s);")
        d.show("output", "s", [[5, 6]])
        yield d

        d = design("members", "structures, classes and containers")
        d.decls += ["typedef struct {int a; o_t o;} m_t;", "m_t m, l [2];",
                    "class box; o_t o; static o_t p; function new(); o = s; endfunction endclass",
                    "box b;", "o_t q [$], a [int], x [2], y;"]
        d.code.append("m.o = s;")
        d.show("member", "m.o", W, at)
        d.code.append("m = '{1, f};")
        d.show("pattern", "m.o", W, at)
        d.code.append("l[1].o = s;")
        d.show("array member", "l[1].o", W, at)
        d.code.append("b = new; y = b.o;")
        d.show("property", "y", W, at)
        d.code.append("b.o = '{}; b.o = f; y = b.o;")
        d.show("property array", "y", W, at)
        d.code.append("box::p = s; y = box::p;")
        d.show("static property", "y", W, at)
        d.code.append("q.push_back(s); q.push_front(f); y = q[1];")
        d.show("queue", "y", W, at)
        d.code.append("q[0] = '{}; q[0] = s; y = q[0];")
        d.show("queue element", "y", W, at)
        d.code.append("a[5] = s; y = a[5];")
        d.show("associative", "y", W, at)
        d.code.append("x[1] = s; y = x[1];")
        d.show("fixed array", "y", W, at)
        yield d

        d = design("compare", "comparison and the conditional operator")
        d.decls += ["logic u = 'x;", "bit c = 1;"]
        d.code.append("o = s;")
        d.say("equal", "o == s", 1)
        d.say("not equal", "o != s", 0)
        d.code.append(f"o[1][{at[1]}] = 9;")
        d.say("other value", "o == s", 0)
        d.code.append("o = c ? s : o;")
        d.show("chosen", "o", W, at)
        d.code.append(f"o[1][{at[1]}] = 9; o = u ? o : s;")
        d.show("unknown", "o", [[1, 2], [0, 0]], at)
        yield d

        d = design("processes", "processes, ports and scopes", start=False)
        d.before += [f"module sink(input bit go, input byte x []{dims}, output int y);",
                     "  always @(posedge go) begin",
                     f"    y = 0; foreach (x[i]) y = y * 100 + x[i][{at[0]}] * 10 + x[i][{at[1]}];",
                     "  end", "endmodule", "package pkg;",
                     f"  byte p []{dims};", "endpackage"]
        d.decls += ["int y;", "o_t comb, back;", "bit go;", "sink u(.go(go), .x(s), .y(y));",
                    "always_comb comb = s;", "event e;", "always @(e) back = s;"]
        d.code += ["#1 s = f; #1 -> e; go = 1; #1;"]
        d.say("port", "y", 1234)
        d.show("always_comb", "comb", W, at)
        d.show("always", "back", W, at)
        d.code.append("pkg::p = s;")
        d.show("package", "pkg::p", W, at)
        d.code += ["fork", "  begin", "    automatic o_t z = s;", "    #1 o = z;", "  end", "join"]
        d.show("fork", "o", W, at)
        yield d


# --- Fixed-size targets --------------------------------------------------------------------

def fixed():
    d = Design("fixed_target", "fixed-size arrays from dynamic arrays of rows")
    prepare(d)
    d.decls += ["byte a [2][2];", "byte b [1:0][1:0];", "byte w [3][2];",
                "typedef struct {byte m [2][2]; int x;} m_t;", "m_t m;",
                "function automatic int first(byte x [2][2]);",
                "  return x[0][0] * 100 + x[1][1];", "endfunction"]
    d.code += ["s = t;", "w = s;", '$display("whole: %p", w);']
    d.expected.append("whole: '{'{1, 2}, '{3, 4}, '{5, 6}}")
    d.code += ["s = f;", "a = s;", '$display("same: %p", a);']
    d.expected.append("same: '{'{1, 2}, '{3, 4}}")
    d.code += ["b = s;", '$display("down: %0d %0d %0d %0d", b[1][1], b[1][0], b[0][1], b[0][0]);']
    d.expected.append("down: 1 2 3 4")
    d.code += ["w = {r, s};", '$display("items: %p", w);']
    d.expected.append("items: '{'{7, 8}, '{1, 2}, '{3, 4}}")
    d.code += ["w = {s, t[2]};", '$display("items with a row: %p", w);']
    d.expected.append("items with a row: '{'{1, 2}, '{3, 4}, '{5, 6}}")
    d.code += ["a = '{default: 0}; a <= s; #1;", '$display("nonblocking: %p", a);']
    d.expected.append("nonblocking: '{'{1, 2}, '{3, 4}}")
    d.code += ["m.m = s;", '$display("member: %p", m);']
    d.expected.append("member: '{m:'{'{1, 2}, '{3, 4}}, x:0}")
    d.code.append('$display("argument: %0d", first(s));')
    d.expected.append("argument: 104")
    d.code += ["s = t;", "a = s[1:2];", '$display("slice: %p", a);']
    d.expected.append("slice: '{'{3, 4}, '{5, 6}}")
    d.code += ["a = s[n -: 2];", '$display("slice at an index: %p", a);']
    d.expected.append("slice at an index: '{'{1, 2}, '{3, 4}}")
    yield d

    d = Design("fixed_target_size", "a dynamic array of rows with another size assigns nothing")
    prepare(d)
    d.error = "the source array has not as many elements as its fixed-size target"
    d.reported = "a = s;"
    d.decls.append("byte a [2][2] = '{'{6, 6}, '{6, 6}};")
    d.code += ["s = t;", "a = s;", '$display("kept: %p", a);', "s = new[2](s);", "a = s;",
               '$display("now: %p", a);']
    d.expected += ["kept: '{'{6, 6}, '{6, 6}}", "now: '{'{1, 2}, '{3, 4}}"]
    yield d


def files():
    out = {}
    for part in (elements, sources, uses, fixed):
        for d in part():
            test = PREFIX + d.name
            assert f"{test}.sv" not in out, test
            text = "\n".join([
                "/*", f":name: {test}", f":description: {d.title}", ":tags: arrays",
                ":type: simulation", ":lrm: 1800-2023 6.22.2 7.4.5 7.5 7.6 10.10",
                ":oracle: spec", ":spec_check: ai",
                f":fourstate: {'yes' if d.fourstate else 'no'}", ":nondeterministic: no",
                f":generator: gen_fixed_row_array_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{test}.expected",
                *([f":expected_stderr: @{test}.stderr"] if d.error else []), "*/",
                "// Generated by tools/gen_fixed_row_array_matrix.py; change the generator, not "
                "this file.", *d.body()]) + "\n"
            out[f"{test}.sv"] = text
            out[f"{test}.expected"] = "\n".join(d.expected) + "\n"
            if d.error:
                at = text.split("\n").index(f"    {d.reported}") + 1
                out[f"{test}.stderr"] = f"{test}.sv:{at}: error: {d.error} [top @ 0ns]\n"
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
