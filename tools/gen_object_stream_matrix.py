#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of objects in streams (TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_object_stream_matrix.py           # writes the files
  tools/gen_object_stream_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 11.4.14.1, 11.4.14.3, 11.4.14.4; VALUE_SEMANTICS.md
8): a class handle in a stream stands for the data members of its object,
those of the base class first, then in declaration order; which class
that is, the object decides. Static properties are no part of an object.
A null handle is skipped. Unpacking writes into the objects that there
are and makes none, so an array of handles keeps its size, but a with
range makes a variable-size array hold its elements, new ones null. The
first dynamically sized item that is met, in an object or outside, takes
the bits that no item of a fixed size needs, in whole elements, and later
ones are left empty.

The axes: the target or operand (FORMS: an object, one of a derived class
through a base handle, a null handle, a property, an element, objects in
objects, dynamically sized items in objects and in structures, fixed-size,
dynamic and associative arrays of handles, with ranges of handles) x >>,
<<, << 8 and << 3 x packing and unpacking; for unpacking, a source of just
the bits of the fixed-size items, one of 16 bits more and one of 21 more.
The container changes with the form: a module's initial procedure, an
automatic task, a class method, a package function. The errors: fewer
bits than the objects need, and objects of a class whose own properties
cannot be streamed (tests/cli/run_object_stream_tests.py). The expected
output is computed here by the rules. All are simulation tests in
tests/suite/values/.
"""

import argparse
import itertools
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gen_dynamic_stream_matrix import OPERATORS, bits, pack_reorder, unpack_reorder  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "object_stream_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

CONTAINERS = ("initial", "task", "class_method", "package_function")
TYPES = """class plain;
  static int made;
  byte a;
  local static real scale;
endclass
class more extends plain;
  shortint b;
endclass
class most extends more;
  bit [2:0] c;
  bit d[2];
endclass
class grown extends plain;
  byte q[$];
  bit [4:0] z;
endclass
class named;
  string s;
  byte e;
endclass
class outer;
  byte first;
  plain one;
  plain two[2];
  plain some[$];
  byte last;
endclass
typedef struct { byte h; plain o; bit [3:0] d[]; byte t; } record_t;"""


class Form:
    """Items: (expression, kind, width of an element); `makes` are the
    statements that make the objects, `more` what is printed besides."""

    def __init__(self, about, declarations, makes, operands, items, more=(), pack=True):
        self.about, self.declarations, self.makes = about, declarations, makes
        self.operands, self.items, self.more, self.pack = operands, items, more, pack


FORMS = {
    "own": Form("an object", ["plain o;"], ["o = new;"], "o", [("o.a", "fixed", 8)]),
    "derived": Form("an object of a derived class through a base handle",
                    ["plain o;", "most m;"], ["m = new; o = m;"], "o",
                    [("m.a", "fixed", 8), ("m.b", "fixed", 16), ("m.c", "fixed", 3),
                     ("m.d[0]", "fixed", 1), ("m.d[1]", "fixed", 1)]),
    "null": Form("a null handle between two bytes", ["plain o;", "byte x, y;"], [], "x, o, y",
                 [("x", "fixed", 8), ("y", "fixed", 8)], ["o == null"]),
    "property": Form("a property that is a handle", ["outer u;"], ["u = new; u.one = new;"],
                     "u.one", [("u.one.a", "fixed", 8)]),
    "element": Form("an element of a queue of handles", ["plain hq[$];", "bit [2:0] x;"],
                    ["hq.push_back(null); hq.push_back(null); hq[1] = new;"], "hq[1], x",
                    [("hq[1].a", "fixed", 8), ("x", "fixed", 3)]),
    "nested": Form("objects in an object", ["outer u;"],
                   ["u = new; u.one = new; u.two[1] = new;",
                    "u.some.push_back(null); u.some.push_back(null); u.some[0] = new;"], "u",
                   [("u.first", "fixed", 8), ("u.one.a", "fixed", 8), ("u.two[1].a", "fixed", 8),
                    ("u.some[0].a", "fixed", 8), ("u.last", "fixed", 8)],
                   ["u.two[0] == null", "u.some.size()"]),
    "dynamic": Form("an object with a queue, and a byte", ["plain o;", "grown g;", "byte x;"],
                    ["g = new; o = g;"], "o, x",
                    [("g.a", "fixed", 8), ("g.q", "queue", 8), ("g.z", "fixed", 5),
                     ("x", "fixed", 8)]),
    "two_dynamic": Form("two objects with queues and a queue",
                        ["grown g, h;", "bit [3:0] nq[$];"], ["g = new; h = new;"], "g, h, nq",
                        [("g.a", "fixed", 8), ("g.q", "queue", 8), ("g.z", "fixed", 5),
                         ("h.a", "fixed", 8), ("h.q", "queue", 8), ("h.z", "fixed", 5),
                         ("nq", "queue", 4)]),
    "string": Form("an object with a string", ["named n;"], ["n = new;"], "n",
                   [("n.s", "string", 8), ("n.e", "fixed", 8)]),
    "record": Form("a structure with a handle and a dynamic array", ["record_t r;"],
                   ["r.o = new;"], "r",
                   [("r.h", "fixed", 8), ("r.o.a", "fixed", 8), ("r.d", "queue", 4),
                    ("r.t", "fixed", 8)]),
    "fixed_array": Form("a fixed-size array of handles", ["plain fa[3:1];"],
                        ["fa[3] = new; fa[1] = new;"], "fa",
                        [("fa[3].a", "fixed", 8), ("fa[1].a", "fixed", 8)], ["fa[2] == null"]),
    "dynamic_array": Form("a dynamic array of handles and a queue", ["plain da[];", "byte q[$];"],
                          ["da = new[3]; da[0] = new; da[2] = new;"], "da, q",
                          [("da[0].a", "fixed", 8), ("da[2].a", "fixed", 8), ("q", "queue", 8)],
                          ["da.size()", "da[1] == null"]),
    "assoc_array": Form("an associative array of handles", ["plain aa[int];"],
                        ["aa[7] = new; aa[-2] = new; aa[3] = null;"], "aa",
                        [("aa[-2].a", "fixed", 8), ("aa[7].a", "fixed", 8)], ["aa.num()"],
                        pack=None),
    "range": Form("a constant range of a fixed-size array of handles, and a byte",
                  ["plain fa[4];", "byte x;"], ["foreach (fa[i]) if (i != 1) fa[i] = new;"],
                  "fa with [1:2], x", [("fa[2].a", "fixed", 8), ("x", "fixed", 8)]),
    "range_down": Form("a constant range of a fixed-size array with a falling range",
                       ["plain fa[3:0];"], ["foreach (fa[i]) fa[i] = new;"], "fa with [1+:2]",
                       [("fa[2].a", "fixed", 8), ("fa[1].a", "fixed", 8)]),
    "range_variable": Form("a range of a queue of handles whose bounds are variables, and a byte",
                           ["plain hq[$];", "byte x;", "int lo, n;"],
                           ["hq.push_back(null); hq.push_back(null); hq.push_back(null);",
                            "hq[0] = new; hq[2] = new; lo = 1; n = 2;"], "hq with [lo +: n], x",
                           [("hq[2].a", "fixed", 8), ("x", "fixed", 8)], ["hq.size()"]),
    "range_beyond": Form("a range that goes beyond a queue of handles",
                         ["plain hq[$];", "byte x;"], ["hq.push_back(null); hq[0] = new;"],
                         "hq with [0:3], x", [("hq[0].a", "fixed", 8), ("x", "fixed", 8)],
                         ["hq.size()"]),
    "range_grown": Form("a range of a dynamic array of handles whose objects have a queue",
                        ["grown da[];", "byte x;"], ["da = new[3]; da[1] = new; da[2] = new;"],
                        "da with [1:4], x",
                        [("da[1].a", "fixed", 8), ("da[1].q", "queue", 8), ("da[1].z", "fixed", 5),
                         ("da[2].a", "fixed", 8), ("da[2].q", "queue", 8), ("da[2].z", "fixed", 5),
                         ("x", "fixed", 8)], ["da.size()"]),
}
# What the expressions beside the items give, before and after unpacking.
VALUES = {"o == null": "1", "u.two[0] == null": "1", "u.some.size()": "2", "fa[2] == null": "1",
          "da.size()": "3", "da[1] == null": "1", "aa.num()": "3", "hq.size()": "3"}
GROWN = {"range_beyond": ("1", "4"), "range_grown": ("3", "5")}


def pattern(count, seed):
    """Some bits that are not the same in any two places nearby."""
    state, out = 0x5A37 ^ (seed * 0x1D3), ""
    for _ in range(count):
        state = (state * 1103515245 + 12345) & 0x7FFFFFFF
        out += str(state >> 16 & 1)
    return out


def show(expression, kind, width):
    if kind == "fixed":
        return f'$write("%b ", {expression});'
    if kind == "string":
        return (f'for (int i = 0; i < {expression}.len(); i++) $write("%b", {expression}[i]); '
                f'$write("#%0d ", {expression}.len());')
    return (f'foreach ({expression}[i]) $write("%b", {expression}[i]); '
            f'$write("#%0d ", {expression}.size());')


def shown(kind, value):
    if kind == "fixed":
        return value + " "
    if kind == "string":
        value = [v for v in value if "1" in v]  # A zero byte adds nothing (7.6).
    return "".join(value) + f"#{len(value)} "


def besides(tag, form, unpacked):
    grown = GROWN.get(tag)
    for expression in form.more:
        yield grown[unpacked] if grown else VALUES[expression]


def print_line(form):
    return "    " + " ".join(show(*item) for item in form.items) + ' $display("' + \
        " ".join(["|"] + ["%0d"] * len(form.more)) + '"' + \
        "".join(f", {e}" for e in form.more) + ");"


def printed(tag, form, values, unpacked):
    line = "".join(shown(kind, value) for (_, kind, _), value in zip(form.items, values))
    return line + " ".join(["|", *besides(tag, form, unpacked)])


def pack_lines(form, seed):
    """The statements that give every item a value, and those values."""
    lines, values = [], []
    for n, (expression, kind, width) in enumerate(form.items):
        if kind == "fixed":
            value = pattern(width, seed + n)
            lines.append(f"    {expression} = {width}'b{value};")
        else:
            value = [pattern(width, seed + 10 * n + k) for k in range(2 + n % 2)]
            if kind == "string":
                value = [bits(ord(c), 8) for c in "aR~"]
                lines.append(f'    {expression} = "aR~";')
            else:
                items = ", ".join(f"{width}'b{v}" for v in value)
                lines.append(f"    {expression} = '{{{items}}};")
        values.append(value)
    return lines, values


def packed(values):
    return "".join(v if isinstance(v, str) else "".join(v) for v in values)


def pack_body(tag, form):
    lines, expected = [], []
    fill, values = pack_lines(form, len(tag))
    lines += fill
    for text, k in OPERATORS.values():
        stream = pack_reorder(packed(values), k)
        lines.append(f"    bs = {{{text} {{{form.operands}}}}}; foreach (bs[i]) "
                     '$write("%b", bs[i]); $display(" %0d", bs.size());')
        expected.append(f"{stream} {len(stream)}")
        lines.append(f'    wide = {{{text} {{{form.operands}}}}}; $display("%b", wide);')
        expected.append(stream.ljust(120, "0"))
    lines.append(print_line(form))
    expected.append(printed(tag, form, values, False))
    return ["bit bs[$];", "bit [119:0] wide;"], lines, expected


def unpack(form, source, k):
    fixed = sum(width for _, kind, width in form.items if kind == "fixed")
    share, used = 0, fixed
    for _, kind, width in form.items:
        if kind != "fixed":
            share = (len(source) - fixed) // width
            used += share * width
            break
    # The bits used are known before the run only when every range is.
    if "lo" in form.operands:
        used = len(source)
    stream = unpack_reorder(source[:used], k)
    at, values = 0, []
    for _, kind, width in form.items:
        if kind == "fixed":
            values.append(stream[at:at + width])
            at += width
            continue
        values.append([stream[at + n * width:at + (n + 1) * width] for n in range(share)])
        at += share * width
        share = 0
    return values


def unpack_body(tag, form):
    lines, expected = [], []
    fixed = sum(width for _, kind, width in form.items if kind == "fixed")
    for n, ((text, k), extra) in enumerate(itertools.product(OPERATORS.values(), (0, 16, 21))):
        source = pattern(fixed + extra, 3 * n + len(tag))
        lines.append(f"    {{{text} {{{form.operands}}}}} = {len(source)}'b{source};")
        lines.append(print_line(form))
        expected.append(printed(tag, form, unpack(form, source, k), True))
    return [], lines, expected


def design(container, declarations, body):
    inside = [f"    {line}" for line in declarations] + body
    types = TYPES.splitlines()
    if container == "initial":
        return types + ["module top;", "  initial begin"] + inside + ["  end", "endmodule"]
    if container == "task":
        return (types + ["module top;", "  task automatic run();"] + inside
                + ["  endtask", "  initial run();", "endmodule"])
    if container == "class_method":
        return (types + ["class runner;", "  function void run();"] + inside
                + ["  endfunction", "endclass", "module top;", "  runner r = new;",
                   "  initial r.run();", "endmodule"])
    return (["package p;"] + [f"  {line}" for line in types]
            + ["  function automatic void run();"] + inside
            + ["  endfunction", "endpackage", "module top;", "  initial p::run();", "endmodule"])


def header(name, description, extra):
    return ["/*", f":name: {name}", f":description: {description}",
            ":tags: values streaming class", ":type: simulation",
            ":lrm: 1800-2023 11.4.14.1 11.4.14.3 11.4.14.4", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_object_stream_matrix.py@{VERSION}", ":top_module: top", *extra, "*/",
            "// Generated by tools/gen_object_stream_matrix.py; change the generator, not this "
            "file."]


def files():
    out = {}
    for n, (tag, form) in enumerate(FORMS.items()):
        ways = [("pack", pack_body)] + ([] if form.pack is None else [("unpack", unpack_body)])
        for shift, (way, make) in enumerate(ways):
            container = CONTAINERS[(n + shift) % len(CONTAINERS)]
            declarations, body, expected = make(tag, form)
            name = f"{PREFIX}{way}_{tag}"
            lines = header(name, f"{way}ing {form.about}, in a {container.replace('_', ' ')}",
                           [f":expected_stdout: @{name}.expected"])
            lines += design(container, form.declarations + declarations,
                            [f"    {line}" for line in form.makes] + body)
            out[f"{name}.sv"] = "\n".join(lines) + "\n"
            out[f"{name}.expected"] = "\n".join(expected) + "\n"
    for tag in ("own", "nested", "range", "range_variable"):
        form = FORMS[tag]
        name = f"{PREFIX}fewer_{tag}"
        fixed = sum(width for _, kind, width in form.items if kind == "fixed")
        source = f"src = '{{{', '.join(['1'] * (fixed - 1))}}};"
        statement = f"    {{>> {{{form.operands}}}}} = src;"
        lines = header(name, f"fewer bits than needed for {form.about}",
                       [":expected_stdout: final ran", ":expected_exit: 2",
                        f":expected_stderr: @{name}.stderr"])
        lines += design("initial", form.declarations + ["bit src[$];"],
                        [f"    {line}" for line in form.makes]
                        + [f"    {source}", statement, '    $display("not reached");'])
        lines.insert(len(lines) - 1, '  final $display("final ran");')
        line = lines.index(statement) + 1
        out[f"{name}.sv"] = "\n".join(lines) + "\n"
        out[f"{name}.stderr"] = (f"{name}.sv:{line}: error: stream has fewer bits than its targets "
                                 "need [top @ 0ns]\n")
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
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            stale.append(path)
            if not args.check:
                path.write_text(text, encoding="utf-8")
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
