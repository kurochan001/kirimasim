#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of containers of structures inside other types
(TEST_SUITE.md, "Mechanism matrix").

  tools/gen_enclosed_struct_container_matrix.py           # writes the files
  tools/gen_enclosed_struct_container_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.2, 7.4, 7.5, 7.6, 7.8, 7.10, 11.2.2, 13.5): a queue, a
dynamic array or an associative array of an unpacked structure is a data type
as any other, so that it can be a member of a structure and an element of a
fixed-size array. An assignment of the whole copies every element, two values
are equal when all their elements are, and a reference leads to the original.

The axes: the container (a queue, a bounded queue, a dynamic array, an
associative array indexed by int or by string, a queue of queues) x what it is
in (a fixed-size array, an array of two dimensions, a structure, an array in a
structure, an array of structures, a structure in a structure, and a queue, a
dynamic array and an associative array of structures). Each of these designs
does the same with a variable in each place: a module, a package, an instance,
an interface through a virtual interface, a block (automatic and static), a
class (a property, a static one and one seen by a method). A step fills the
containers, writes elements and their members at constant and other indices,
copies the whole and a part, passes it in every direction, returns it,
compares it, calls methods, walks it with foreach and prints it with %p.
The expected output is computed here by a model of the rules.

`SITUATIONS` are what a program does with such types besides: declared
defaults in every place, ports and parameters, mailboxes and patterns, array
methods, streams, objects, processes and observers, functions of constants and
tagged unions. Their output is written out. All are simulation tests in
tests/suite/containers/.
"""

import argparse
import copy
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "containers"
PREFIX = "enclosed_struct_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

CONTAINERS = {"queue": "[$]", "bounded": "[$:3]", "dynamic": "[]", "assoc": "[int]",
              "string_assoc": "[string]", "nested": "[$][$]"}
WORDS = {"queue": "a queue", "bounded": "a bounded queue", "dynamic": "a dynamic array",
         "assoc": "an associative array", "string_assoc": "an associative array of strings",
         "nested": "a queue of queues"}
# Name: what it is, the type, the statements that make its two containers, and
# the paths to them with constant indices and with others (one is 1).
SHAPES = {
    "array": ("a fixed-size array", "typedef list_t all_t[2];", "", ("[0]", "[1]"),
              ("[one - 1]", "[one]")),
    "rows": ("an array of two dimensions", "typedef list_t all_t[1:0][3:2];", "",
             ("[1][2]", "[0][3]"), ("[one][one + 1]", "[1 - one][3]")),
    "member": ("a structure", "typedef struct { int n; list_t a; list_t b; } all_t;", "",
               (".a", ".b"), (".a", ".b")),
    "member_array": ("an array in a structure",
                     "typedef struct { list_t c[2]; int n; } all_t;", "", (".c[0]", ".c[1]"),
                     (".c[one - 1]", ".c[one]")),
    "structures": ("an array of structures",
                   "typedef struct { int n; list_t c; } part_t; typedef part_t all_t[2];", "",
                   ("[0].c", "[1].c"), ("[one - 1].c", "[one].c")),
    "nested_member": ("a structure in a structure",
                      "typedef struct { struct { list_t a; int k; } s; list_t b; int n; } all_t;",
                      "", (".s.a", ".b"), (".s.a", ".b")),
    "queue_member": ("a queue of structures",
                     "typedef struct { int n; list_t c; } part_t; typedef part_t all_t[$];",
                     "begin automatic part_t none; L = '{none, none}; end", ("[0].c", "[$].c"),
                     ("[one - 1].c", "[one].c")),
    "dynamic_member": ("a dynamic array of structures",
                       "typedef struct { list_t c; int n; } part_t; typedef part_t all_t[];",
                       "L = new[2];", ("[0].c", "[1].c"), ("[one - 1].c", "[one].c")),
    "assoc_member": ("an associative array of structures",
                     "typedef struct { list_t c; int n; } part_t; typedef part_t all_t[string];",
                     'L["x"].n = 0; L["y"].n = 0;', ('["x"].c', '["y"].c'),
                     ('[one == 1 ? "x" : "y"].c', '[one == 1 ? "y" : "x"].c')),
}
# Name: how it is declared, and its name.
PLACES = ("module", "package", "instance", "interface", "automatic", "static", "property",
          "static_property", "method")


class Item:
    """A structure of the containers: {int n; string s = "-"; logic [3:0] b = 9; int d[2];}"""

    def __init__(self, n=None):
        self.n, self.s, self.b, self.d = (0, "-", 9, [0, 0]) if n is None else (
            n, f"s{n}", n & 15, [n, -n])

    def __eq__(self, other):
        return vars(self) == vars(other)

    def shown(self):
        return f"{self.n}/{self.s}/{self.b:x}/{self.d[1]}"

    def pattern(self):
        return f"'{{n:{self.n}, s:\"{self.s}\", b:{self.b}, d:'{{{self.d[0]}, {self.d[1]}}}}}"


class Model:
    """A container: a list, a list of lists or a dictionary."""

    def __init__(self, c):
        self.c, self.maps = c, "assoc" in c
        self.value = {} if self.maps else []

    def index(self, k):
        return f"k{k}" if self.c == "string_assoc" else k

    def put(self, items):
        if self.c == "nested":
            self.value = [[i, Item(i.n + 10)] for i in items]
        elif self.maps:
            self.value = {self.index(k): i for k, i in enumerate(items)}
        else:
            self.value = list(items)

    def items(self):
        rows = self.value.values() if self.maps else self.value
        return [i for row in rows for i in row] if self.c == "nested" else list(rows)

    def shown(self):
        out = f"{len(self.value)}:"
        if self.c == "nested":
            return out + "".join(f" {k}.{j}={i.shown()}" for k, row in enumerate(self.value)
                                 for j, i in enumerate(row))
        rows = sorted(self.value.items()) if self.maps else enumerate(self.value)
        return out + "".join(f" {k}={i.shown()}" for k, i in rows)

    def pattern(self):
        if self.c == "nested":
            return "'{" + ", ".join("'{" + ", ".join(i.pattern() for i in row) + "}"
                                    for row in self.value) + "}"
        if not self.maps:
            return "'{" + ", ".join(i.pattern() for i in self.value) + "}"
        key = '"{}"' if self.c == "string_assoc" else "{}"
        return "'{" + ", ".join(f"{key.format(k)}:{i.pattern()}"
                                for k, i in sorted(self.value.items())) + "}"


def key(c, k):
    return f'"k{k}"' if c == "string_assoc" else str(k)


def element(c, path, k):
    """The structure at index k, the second one of a row."""
    return f"{path}[{key(c, k)}]" + ("[1]" if c == "nested" else "")


def fill(c, path, first, count):
    """Statements that give an empty container `count` elements from mk(first)."""
    items = [f"mk({first + k})" for k in range(count)]
    if c in ("queue", "bounded"):
        return " ".join(f"{path}.push_back({i});" for i in items)
    if c == "nested":
        return " ".join(f"{path}.push_back('{{{i}, mk({first + k + 10})}});"
                        for k, i in enumerate(items))
    made = f"{path} = new[{count}]; " if c == "dynamic" else ""
    return made + " ".join(f"{path}[{key(c, k)}] = {i};" for k, i in enumerate(items))


def whole(shape, a, b, numbers):
    """What %p prints of the whole."""
    a, b = a.pattern(), b.pattern()
    n = numbers
    empty = "'{}"
    return {
        "array": f"'{{{a}, {b}}}",
        "rows": f"'{{'{{{empty}, {a}}}, '{{{b}, {empty}}}}}",
        "member": f"'{{n:{n[0]}, a:{a}, b:{b}}}",
        "member_array": f"'{{c:'{{{a}, {b}}}, n:{n[0]}}}",
        "structures": f"'{{'{{n:{n[0]}, c:{a}}}, '{{n:{n[1]}, c:{b}}}}}",
        "nested_member": f"'{{s:'{{a:{a}, k:{n[1]}}}, b:{b}, n:{n[0]}}}",
        "queue_member": f"'{{'{{n:{n[0]}, c:{a}}}, '{{n:{n[1]}, c:{b}}}}}",
        "dynamic_member": f"'{{'{{c:{a}, n:{n[0]}}}, '{{c:{b}, n:{n[1]}}}}}",
        "assoc_member": f"'{{\"x\":'{{c:{a}, n:{n[0]}}}, \"y\":'{{c:{b}, n:{n[1]}}}}}",
    }[shape]


# The members beside the containers.
NUMBERS = {"array": (), "rows": (), "member": (".n",), "member_array": (".n",),
           "structures": ("[0].n", "[1].n"), "nested_member": (".n", ".s.k"),
           "queue_member": ("[0].n", "[1].n"), "dynamic_member": ("[0].n", "[1].n"),
           "assoc_member": ('["x"].n', '["y"].n')}


class Step:
    """The statements for one place, with the lines that they print."""

    def __init__(self, c, shape, place, name):
        self.c, self.place, self.name = c, place, name
        self.shape = shape
        self.fixed, self.other = SHAPES[shape][3:]
        self.lines, self.expected = [], []
        self.state = [Model(c), Model(c)]
        self.numbers = [0, 0]

    def do(self, text):
        self.lines.append(text)

    def path(self, k, other=False):
        return self.name + (self.other if other else self.fixed)[k]

    def show(self, what, name=None, state=None):
        a, b = state or self.state
        self.do(f'show("{self.place} {what}", {name or self.name});')
        self.expected.append(f"{self.place} {what} {a.shown()} | {b.shown()}")

    def prints(self, what, form, arguments, text):
        self.do(f'$display("{self.place} {what} {form}", {arguments});')
        self.expected.append(f"{self.place} {what} {text}")

    def at(self, k, index):
        row = self.state[k].value[self.state[k].index(index)]
        return row[1] if self.c == "nested" else row

    def run(self):
        c, name = self.c, self.name
        made = SHAPES[self.shape][2].replace("L", name)
        if made:
            self.do(made)
        self.show("empty")
        for k, (first, count) in enumerate(((1, 2), (4, 3))):
            self.do(fill(c, self.path(k), first, count))
            self.state[k].put([Item(first + n) for n in range(count)])
        for n, member in enumerate(NUMBERS[self.shape]):
            self.do(f"{name}{member} = {5 + n};")
            self.numbers[n] = 5 + n
        self.show("filled")
        # The copy keeps its elements.
        self.do(f"w = {name};")
        before = copy.deepcopy(self.state)
        # Writes of a member, a part of one, an element of its array, and all.
        a, b = element(c, self.path(0), 1), element(c, self.path(1, True), 2)
        self.do(f'{a}.n = 40; {a}.b[2:1] = 0; {b}.s = {{{b}.s, "!"}}; {b}.d[one] += 7; {b}.n++;')
        first, second = self.at(0, 1), self.at(1, 2)
        first.n, first.b = 40, first.b & 9
        second.s += "!"
        second.d[1] += 7
        second.n += 1
        third = element(c, self.path(1), 0)
        self.do(f"{third} = {a};")
        self.replace(1, 0, copy.deepcopy(first))
        self.show("written")
        self.show("copy", "w", before)
        self.prints("equal", "%0d %0d %0d %0d",
                    f"{name} == w, {name} != w, {self.path(0)} == {self.path(0)}, "
                    f"{self.path(1)} === w{self.fixed[1]}", "0 1 1 0")
        self.prints("whole", "%p", name, whole(self.shape, *self.state, self.numbers))
        # A container from another place, a pattern, a method.
        self.do(f"{self.path(0, True)} = w{self.other[1]};")
        self.state[0] = copy.deepcopy(before[1])
        self.show("part")
        self.do(f"{self.path(1)} = " + {
            "nested": "'{'{mk(7)}, '{mk(8), mk(9)}}",
            "assoc": "'{1: mk(7), 5: mk(8)}",
            "string_assoc": '\'{"k1": mk(7), "z": mk(8)}'}.get(c, "'{mk(7), mk(8)}") + ";")
        self.state[1].value = {
            "nested": [[Item(7)], [Item(8), Item(9)]], "assoc": {1: Item(7), 5: Item(8)},
            "string_assoc": {"k1": Item(7), "z": Item(8)}}.get(c, [Item(7), Item(8)])
        total = sum(i.n for m in self.state for i in m.items())
        self.prints("pattern", "%0d %0d", f"{self.size(1)}, total({name})", f"2 {total}")
        self.arguments(before)
        self.methods()

    def size(self, k):
        return self.path(k) + (".num()" if self.state[k].maps else ".size()")

    def replace(self, k, index, item):
        m = self.state[k]
        if self.c == "nested":
            m.value[index][1] = item
        else:
            m.value[m.index(index)] = item

    def arguments(self, before):
        name = self.name
        # By reference: the whole, a container and an element.
        self.do(f"change({name});")
        self.change()
        self.show("ref")
        self.do(f"grow({self.path(0)});")
        self.grow(0)
        self.do(f"bump({element(self.c, self.path(0, True), 1)});")
        self.at(0, 1).n += 100
        self.show("references")
        self.do(f"swap({name}, w);")
        after = copy.deepcopy(self.state)
        self.state[:] = [copy.deepcopy(before[0]), copy.deepcopy(before[1])]
        self.show("inout")
        self.show("inout w", "w", after)
        self.do(f"give({name});")
        self.given()
        self.show("output")
        self.do(f"{name} = one == 1 ? made(2) : {name};")
        self.given(2)
        self.show("result")

    def change(self):
        for m in self.state:
            first = m.value[min(m.value)] if m.maps else m.value[0]
            (first[0] if self.c == "nested" else first).b = 3

    def grow(self, k):
        m = self.state[k]
        if self.c == "nested":
            m.value.append([Item(20)])
        elif self.c == "bounded":
            m.value[-1] = Item(20)
        elif not m.maps:
            m.value.append(Item(20))
        else:
            m.value["zz" if self.c == "string_assoc" else 20] = Item(20)

    def given(self, count=1):
        for k, m in enumerate(self.state):
            m.value = {} if m.maps else []
            m.put([Item(30 + k + n) for n in range(count)])

    def methods(self):
        c = self.c
        path = self.path(0, True)
        total = sum(i.n for i in self.state[0].items())
        if c != "nested":
            self.prints("sum", "%0d", f"{path}.sum with (item.n)", total)
            if c != "bounded" and not self.state[0].maps:
                self.do(f"begin automatic item_t some[$] = {path}.find with (item.n > 30); "
                        f'$display("{self.place} find %0d %s", some.size(), some[0].s); end')
                self.expected.append(f"{self.place} find 1 s31")
        self.do(f"{self.path(1)}.delete();")
        self.state[1].value = {} if self.state[1].maps else []
        self.show("deleted")


def declarations(c, shape):
    dims = CONTAINERS[c]
    _, types, _, fixed, _ = SHAPES[shape]
    at = "%0s" if c == "string_assoc" else "%0d"
    args = "{e}.n, {e}.s, {e}.b, {e}.d[1]"
    if c == "nested":
        each = ('foreach (v[i, k]) list = {list, $sformatf(" %0d.%0d=%0d/%s/%h/%0d", i, k, '
                + args.format(e="v[i][k]") + ")};")
    else:
        each = (f'foreach (v[i]) list = {{list, $sformatf(" {at}=%0d/%s/%h/%0d", i, '
                + args.format(e="v[i]") + ")};")
    size = "v.num()" if "assoc" in c else "v.size()"
    grow = {"nested": "v.push_back('{mk(20)});", "queue": "v.push_back(mk(20));",
            "bounded": "v[$] = mk(20);", "dynamic": "v = new[v.size() + 1](v); "
            "v[v.size() - 1] = mk(20);", "assoc": "v[20] = mk(20);",
            "string_assoc": 'v["zz"] = mk(20);'}[c]
    a, b = fixed
    least = {"assoc": "int k; void'(v.first(k)); v[k].b = 3;",
             "string_assoc": "string k; void'(v.first(k)); v[k].b = 3;",
             "nested": "v[0][0].b = 3;"}.get(c, "v[0].b = 3;")
    made = SHAPES[shape][2].replace("L", "made")
    given = " ".join((fill(c, f"made{path}", 30 + k, 1), fill(c, f"made{path}", 30 + k, 2))[n]
                     for n in (1,) for k, path in enumerate(fixed))
    one = " ".join(fill(c, f"made{path}", 30 + k, 1) for k, path in enumerate(fixed))
    return [
        "package types;",
        "  typedef struct { int n; string s = \"-\"; logic [3:0] b = 9; int d[2]; } item_t;",
        f"  typedef item_t list_t{dims};",
        f"  {types}",
        "  function automatic item_t mk(int n);",
        "    mk.n = n; mk.s = $sformatf(\"s%0d\", n); mk.b = 4'(n); mk.d = '{n, -n};",
        "  endfunction",
        "  function automatic string text(list_t v);",
        f'    string list = $sformatf("%0d:", {size});',
        f"    {each}",
        "    return list;",
        "  endfunction",
        "  function automatic void show(string what, all_t v);",
        f'    $display("%s %s | %s", what, text(v{a}), text(v{b}));',
        "  endfunction",
        "  function automatic int sum(const ref list_t v);",
        "    foreach (v[i" + (", k" if c == "nested" else "") + "]) sum += v[i]"
        + ("[k]" if c == "nested" else "") + ".n;",
        "  endfunction",
        f"  function automatic int total(const ref all_t v); return sum(v{a}) + sum(v{b}); "
        "endfunction",
        f"  function automatic void least(ref list_t v); {least} endfunction",
        f"  function automatic void change(ref all_t v); least(v{a}); least(v{b}); endfunction",
        f"  function automatic void grow(ref list_t v); {grow} endfunction",
        "  function automatic void bump(ref item_t v); v.n += 100; endfunction",
        "  task automatic swap(inout all_t v, inout all_t w);",
        "    automatic all_t t = v; #1; v = w; w = t;",
        "  endtask",
        "  function automatic all_t made(int count);",
        *([f"    {made}"] if made else []),
        f"    if (count == 1) begin {one} end",
        f"    else begin {given} end",
        "  endfunction",
        "  task automatic give(output all_t v); v = made(1); endtask",
        "endpackage",
    ]


NAMES = {"module": "m", "package": "store::m", "instance": "part.m", "interface": "v.m",
         "automatic": "y", "static": "y", "property": "o.m", "static_property": "holder::s",
         "method": "m"}


def source(c, shape):
    steps = {place: Step(c, shape, place, NAMES[place]) for place in PLACES}
    for step in steps.values():
        step.run()
    lines = [*declarations(c, shape),
             "package store; types::all_t m; endpackage",
             "module child; types::all_t m; endmodule",
             "interface bus; types::all_t m; endinterface",
             "package classes;", "  import types::*;", "  class holder;",
             "    all_t m;", "    static all_t s;",
             "    task run(int one);", "      automatic all_t w;",
             *("      " + text for text in steps["method"].lines), "    endtask", "  endclass",
             "endpackage", "module top;", "  import types::*;", "  import classes::*;",
             "  all_t m;", "  int one = 1;", "  child part();", "  bus b();",
             "  virtual bus v = b;", "  holder o = new, p = new;"]
    expected = []
    calls = []
    for place, step in steps.items():
        expected += step.expected
        if place == "method":
            calls.append("p.run(1);")
            continue
        lines.append(f"  task automatic in_{place}();")
        lines.append("    automatic all_t w;")
        if place in ("automatic", "static"):
            lines.append(f"    {place} all_t y;")
        lines += ["    " + text for text in step.lines] + ["  endtask"]
        calls.append(f"in_{place}();")
    lines += ["  initial begin", *("    " + call for call in calls), "  end", "endmodule"]
    return lines, expected


KINDS = """package kinds;
  typedef struct { int n; string s; } item_t;
  typedef item_t list_t[$];
  typedef struct { int k; list_t c; } part_t;
  typedef list_t rows_t[2];
  function automatic item_t mk(int n); return '{n, $sformatf("s%0d", n)}; endfunction
endpackage
import kinds::*;
"""
AB = '\'{\'{n:1, s:"a"}, \'{n:2, s:"b"}}'
DEFAULT = f"'{{k:4, c:{AB}, m:'{{}}}}"
WHOLE = f"'{{p:'{{{DEFAULT}, {DEFAULT}}}, w:'{{'{{'{{n:3, s:\"c\"}}}}, '{{}}}}}}"
# Name: what it is, the source, the lines that it prints.
SITUATIONS = {
    "defaults": ("declared defaults of members, in every place and by every way to begin", """
module top;
  typedef struct { int k = 4; item_t c[$] = '{'{1, "a"}, '{2, "b"}}; item_t m[string]; } own_t;
  typedef struct { own_t p[2]; item_t w[1:0][] = '{'{'{3, "c"}}, '{}}; } whole_t;
  function automatic own_t twice(int k); twice.k = k; twice.c = {twice.c, twice.c}; endfunction
  class box;
    own_t p, q[2];
    whole_t w;
    static own_t s;
    const own_t r = twice(9);
  endclass
  own_t mp, mq[2];
  whole_t mw;
  box o = new;
  function own_t static_result(); endfunction
  function automatic whole_t result(); endfunction
  task automatic local_ones();
    own_t p, q[2];
    whole_t w;
    $display("%p", p); $display("%p", q); $display("%p", w);
    p.c.push_back('{7, "z"}); q[1].c.delete();
    $display("%0d %0d %0d", p.c.size(), q[0].c.size(), q[1].c.size());
  endtask
  initial begin
    $display("%p", o.p); $display("%p", o.q); $display("%p", o.w);
    $display("%p", box::s); $display("%0d %0d %s", o.r.k, o.r.c.size(), o.r.c[3].s);
    $display("%p", mp); $display("%p", mq); $display("%p", mw);
    $display("%p", static_result()); $display("%p", result());
    repeat (2) local_ones();
    begin
      automatic own_t x = '{1, '{}, '{"q": '{5, "v"}}};
      automatic box n = new o;
      $display("%p", x);
      n.p.c.push_back('{8, "y"});
      $display("%0d %0d", n.p.c.size(), o.p.c.size());
    end
  end
endmodule
""", [DEFAULT, f"'{{{DEFAULT}, {DEFAULT}}}", WHOLE, DEFAULT, "9 4 b",
      DEFAULT, f"'{{{DEFAULT}, {DEFAULT}}}", WHOLE, DEFAULT, WHOLE,
      *[DEFAULT, f"'{{{DEFAULT}, {DEFAULT}}}", WHOLE, "3 2 0"] * 2,
      "'{k:1, c:'{}, m:'{\"q\":'{n:5, s:\"v\"}}}", "3 2"]),
    "item_defaults": ("the defaults of what such a container holds, in elements that it makes", """
module top;
  typedef struct { int n = 7; string s = "z"; } own_t;
  typedef struct { own_t c[]; own_t m[int]; } part_t;
  part_t a[2], b[$];
  initial begin
    a[1].c = new[2];
    a[1].m[3].n = 1;
    $display("%p", a);
    b.push_back(a[1]);
    b[0].c = new[3](a[1].c);
    b[0].c[2].s = "y";
    $display("%p", b);
    $display("%0d %s", b[0].m[3].n, b[0].m[3].s);
  end
endmodule
""", ["'{'{c:'{}, m:'{}}, '{c:'{'{n:7, s:\"z\"}, '{n:7, s:\"z\"}}, m:'{3:'{n:1, s:\"z\"}}}}",
      "'{'{c:'{'{n:7, s:\"z\"}, '{n:7, s:\"z\"}, '{n:7, s:\"y\"}}, m:'{3:'{n:1, s:\"z\"}}}}",
      "1 z"]),
    "elaborated": ("parameters, constant functions, ports, generate blocks and packages", """
package store; import kinds::*; part_t p = '{1, '{mk(2)}}; rows_t r; endpackage
interface bus; part_t p; rows_t r; endinterface
module fixed #(part_t P = '{3, '{'{1, "a"}}}) ();
  part_t v = P;
  initial #1 $display("fixed %p %0d", v, P.c.size());
endmodule
module joined(ref part_t p, ref rows_t r);
  initial begin #2 p.c.push_back(mk(7)); r[1].push_back(mk(8)); end
endmodule
module top;
  function automatic int total(int n);
    part_t p[2];
    for (int i = 0; i < n; i++) p[i % 2].c.push_back(mk(i));
    return 10 * p[0].c.size() + p[1].c[$].n;
  endfunction
  localparam int L = total(5);
  localparam part_t R = '{8, '{'{1, "a"}, '{2, "b"}}};
  part_t a = '{5, '{}};
  rows_t b = '{R.c, '{}};
  bus i();
  virtual bus v = i;
  fixed f();
  fixed #('{4, '{'{2, "b"}, '{3, "c"}}}) g();
  joined j(a, b);
  for (genvar n = 0; n < 2; n++) begin : made
    part_t p;
    initial begin p.k = n; p.c.push_back(mk(n + 5)); #3 $display("made %p", p); end
  end
  initial begin
    $display("%0d %0d %p", L, total(4), R);
    v.p.k = 2; v.p.c.push_back(mk(1)); v.r[1].push_back(mk(2)); v.r[1][0].s = {v.r[1][0].s, "x"};
    $display("%p %p %0d", i.p, i.r, v.p.c[0].n);
    foreach (v.r[x, y]) $display("%0d %0d %s", x, y, v.r[x][y].s);
    store::p.c.push_back(mk(3)); store::r[1] = store::p.c;
    $display("%p %0d %s", store::p, store::r[0].size(), store::r[1][1].s);
    $display("%0d", made[1].p.c.size());
    #2 #0 $display("%p %p", a, b);
  end
endmodule
""", ["33 23 '{k:8, c:'{'{n:1, s:\"a\"}, '{n:2, s:\"b\"}}}",
      "'{k:2, c:'{'{n:1, s:\"s1\"}}} '{'{}, '{'{n:2, s:\"s2x\"}}} 1", "1 0 s2x",
      "'{k:1, c:'{'{n:2, s:\"s2\"}, '{n:3, s:\"s3\"}}} 0 s3", "1",
      "fixed '{k:3, c:'{'{n:1, s:\"a\"}}} 1",
      "fixed '{k:4, c:'{'{n:2, s:\"b\"}, '{n:3, s:\"c\"}}} 2",
      "'{k:5, c:'{'{n:7, s:\"s7\"}}} '{'{'{n:1, s:\"a\"}, '{n:2, s:\"b\"}}, '{'{n:8, s:\"s8\"}}}",
      "made '{k:0, c:'{'{n:5, s:\"s5\"}}}", "made '{k:1, c:'{'{n:6, s:\"s6\"}}}"]),
    "messages": ("mailboxes, patterns, tagged unions and random sequences", """
module top;
  typedef union tagged { void none; part_t some; } maybe_t;
  mailbox #(part_t) m = new;
  part_t p, q;
  rows_t r;
  maybe_t u;
  initial begin
    p.k = 2; p.c.push_back(mk(1));
    m.put(p); p.c.push_back(mk(2)); m.put(p); p.c.delete();
    m.peek(q); $display("%p", q);
    m.get(q); m.get(q); $display("%p %0d", q, m.num());
    if (q matches '{.k, .c}) begin c.push_back(mk(k)); $display("%0d %p", c.size(), c[2]); end
    if (q.c matches .c) $display("%s", c[1].s);
    $display("%0d", q.c.size());
    u = tagged some q;
    u.some.c.push_back(mk(3));
    case (u) matches
      tagged some '{.k, .c}: $display("some %0d %0d %s", k, c.size(), c[$].s);
      tagged none: $display("none");
    endcase
    u = tagged none;
    $display("%p", u);
    randsequence (main)
      main: one one;
      one: { automatic rows_t z; z[1].push_back(mk(6)); r[0] = {r[0], z[1]}; };
    endsequence
    $display("%p", r);
  end
endmodule
""", ["'{k:2, c:'{'{n:1, s:\"s1\"}}}", "'{k:2, c:'{'{n:1, s:\"s1\"}, '{n:2, s:\"s2\"}}} 0",
      "3 '{n:2, s:\"s2\"}", "s2", "2", "some 2 3 s3", "'{none}",
      "'{'{'{n:6, s:\"s6\"}, '{n:6, s:\"s6\"}}, '{}}"]),
    "methods": ("array methods, concatenations and patterns of what holds such containers", """
module top;
  part_t p[$], r[$];
  rows_t w;
  list_t q;
  int n[$];
  initial begin
    q = {q, mk(1), mk(2)};
    p = '{'{1, q}, '{2, '{}}, '{3, '{q[1]}}};
    p = {p, part_t'{4, q}};
    $display("%p", p);
    r = p.find with (item.c.size() == 2);
    $display("%0d %0d %0d", r.size(), r[0].k, r[1].k);
    n = p.find_index with (item.c.size() == 0); $display("%p", n);
    $display("%0d %0d", p.sum with (item.c.size()), p[0].c.sum with (item.n));
    n = p.map with (item.c.size() * item.k); $display("%p", n);
    w[0] = p[0].c.find with (item.s == "s2");
    w[1] = {w[0], p[0].c[0]};
    $display("%p", w);
    foreach (p[i]) foreach (p[i].c[j]) $write("%0d%0d ", i, j);
    foreach (w[i, j]) $write("%0d%0d ", i, j);
    $display("");
    void'(p.pop_front()); p.insert(1, r[1]); p.delete(0);
    $display("%0d %0d %0d", p.size(), p[0].k, p[0].c[1].n);
    $display("%0d %0d %0d", w[0] == q, r[0].c == q, r[0] != r[1]);
  end
endmodule
""", ["'{'{k:1, c:'{'{n:1, s:\"s1\"}, '{n:2, s:\"s2\"}}}, '{k:2, c:'{}}, '{k:3, c:'{'{n:2, "
      "s:\"s2\"}}}, '{k:4, c:'{'{n:1, s:\"s1\"}, '{n:2, s:\"s2\"}}}}",
      "2 1 4", "'{1}", "5 3", "'{2, 0, 3, 8}",
      "'{'{'{n:2, s:\"s2\"}}, '{'{n:2, s:\"s2\"}, '{n:1, s:\"s1\"}}}",
      "00 01 20 30 31 00 10 11 ", "3 4 2", "0 1 1"]),
    "created": ("a write of a member creates the entries of all the arrays around it", """
module top;
  typedef struct { int v; string s; } leaf_t;
  typedef struct { string t; leaf_t m[string]; int n; leaf_t q[$]; } mid_t;
  typedef struct { int a; mid_t w[int]; string z; } deep_t;
  mid_t one[string], two[string][int];
  deep_t three[string];
  typedef struct { mid_t a, b; } pair_t;
  class box; pair_t p[string]; endclass
  box o = new;
  function automatic void shown(string what, mid_t v);
    $display("%s %0d <%s> %0d %0d", what, v.n, v.t, v.m.num(), v.q.size());
  endfunction
  function automatic void put(ref int v); v = 5; endfunction
  task automatic inside_task();
    mid_t y[int][string];
    y[2]["b"].m["c"].s = "d"; y[2]["b"].m["c"].v++; y[2]["a"].q.push_back('{1, "e"});
    $display("%0d %0d %0d %p", y.num(), y[2].num(), y.exists(1), y);
  endtask
  initial begin
    one["x"].m["y"].v = 1;
    shown("member", one["x"]); $display("%0d %p", one.num(), one);
    one["z"].q.push_back('{2, "f"});
    shown("queue", one["z"]); $display("%0d %0d", one.num(), one["z"].m.exists("y"));
    put(one["r"].m["y"].v);
    shown("ref", one["r"]); $display("%0d %p", one.num(), one["r"].m);
    two["x"][3].m["y"].s = "g";
    shown("two keys", two["x"][3]); $display("%0d %0d %p", two.num(), two["x"].num(), two);
    two["x"][3].m["w"].v = 4;
    shown("again", two["x"][3]); $display("%0d %p", two["x"].num(), two["x"][3].m);
    three["x"].w[1].m["y"].v = 6;
    shown("three deep", three["x"].w[1]);
    $display("%0d %0d <%s> %p", three.num(), three["x"].a, three["x"].z, three);
    three["x"].w[2].m["y"].v = 7; three["u"].w[2].n = 8;
    $display("%0d %0d %0d %0d", three.num(), three["x"].w.num(), three["u"].w.num(),
             three["u"].w[2].m.num());
    o.p["x"].b.m["y"].v = 9;
    shown("property", o.p["x"].b); shown("beside", o.p["x"].a);
    $display("%0d %p", o.p.num(), o.p["x"].b.m);
    inside_task();
  end
endmodule
""", ["member 0 <> 1 0", "1 '{\"x\":'{t:\"\", m:'{\"y\":'{v:1, s:\"\"}}, n:0, q:'{}}}",
      "queue 0 <> 0 1", "2 0", "ref 0 <> 1 0", "3 '{\"y\":'{v:5, s:\"\"}}", "two keys 0 <> 1 0",
      "1 1 '{\"x\":'{3:'{t:\"\", m:'{\"y\":'{v:0, s:\"g\"}}, n:0, q:'{}}}}", "again 0 <> 2 0",
      "1 '{\"w\":'{v:4, s:\"\"}, \"y\":'{v:0, s:\"g\"}}", "three deep 0 <> 1 0",
      "1 0 <> '{\"x\":'{a:0, w:'{1:'{t:\"\", m:'{\"y\":'{v:6, s:\"\"}}, n:0, q:'{}}}, z:\"\"}}",
      "2 2 1 0", "property 0 <> 1 0", "beside 0 <> 0 0", "1 '{\"y\":'{v:9, s:\"\"}}",
      "1 2 0 '{2:'{\"a\":'{t:\"\", m:'{}, n:0, q:'{'{v:1, s:\"e\"}}}, \"b\":'{t:\"\", "
      "m:'{\"c\":'{v:1, s:\"d\"}}, n:0, q:'{}}}}"]),
    "randomized": ("randomize() leaves such members, which are not random, as they are", """
module top;
  typedef struct { rand bit [3:0] k; list_t c; int n; rand bit [3:0] j[2]; } draw_t;
  class box;
    rand draw_t p, q[2];
    list_t beside[2];
    constraint values { p.k == 5; p.j[1] > 14; foreach (q[i]) q[i].k == i + 7; }
  endclass
  box o = new;
  initial begin
    o.p.c = '{mk(1), mk(2)}; o.p.n = 3; o.q[1].c = '{mk(4)}; o.q[1].n = 6; o.beside[1] = '{mk(5)};
    repeat (3) $display("%0d", o.randomize());
    $display("%0d %p %0d %0d", o.p.k, o.p.c, o.p.n, o.p.j[1]);
    $display("%0d %p %0d", o.q[0].k, o.q[0].c, o.q[0].n);
    $display("%0d %p %0d %p", o.q[1].k, o.q[1].c, o.q[1].n, o.beside);
  end
endmodule
""", ["1", "1", "1", "5 '{'{n:1, s:\"s1\"}, '{n:2, s:\"s2\"}} 3 15", "7 '{} 0",
      "8 '{'{n:4, s:\"s4\"}} 6 '{'{}, '{'{n:5, s:\"s5\"}}}"]),
    "constant_table": ("the default of a constant's associative array (7.9.11), which a copy does not take", """
typedef item_t table_t[string];
typedef struct { int n; table_t m; } tab_t;
module sub #(tab_t P = '{3, '{"a": '{1, "x"}, default: '{9, "d"}}}) ();
  tab_t v = P;
  table_t w;
  initial begin
    $display("%0d %s %0d %s", P.m["a"].n, P.m["a"].s, P.m["zz"].n, P.m["zz"].s);
    w = P.m; w["b"] = P.m["other"];
    $display("%0d %0d %0d %s", v.m.num(), v.m["a"].n, w.num(), w["b"].s);
  end
endmodule
module top; sub s(); endmodule
""", ["1 x 9 d", "1 1 2 d"]),
    "streams": ("bit-streams, $bits, formatting and scanning", """
module top;
  typedef struct { byte a; byte b; } pair_t;
  typedef struct { byte n; pair_t c[$]; } flat_t;
  flat_t f, g[2];
  bit [7:0] b[$], d[];
  part_t p;
  string s;
  int n;
  initial begin
    d = '{1, 2, 3, 4, 5};
    f = flat_t'(d);
    $display("%p %0d", f, $bits(f));
    g[1] = f; g[1].c.push_back('{6, 7});
    b = {>>{g}};
    $display("%p", b);
    b = {<<8{g[1]}};
    $display("%p", b);
    p.k = 1; p.c.push_back(mk(1)); p.c.push_back(mk(2));
    s = $sformatf("%p|%0p", p, p.c); $display("%s", s);
    n = $sscanf("12 ab", "%d %s", p.c[1].n, p.c[0].s);
    $display("%0d %p", n, p);
  end
endmodule
""", ["'{n:1, c:'{'{a:2, b:3}, '{a:4, b:5}}} 40", "'{0, 1, 2, 3, 4, 5, 6, 7}",
      "'{7, 6, 5, 4, 3, 2, 1}",
      "'{k:1, c:'{'{n:1, s:\"s1\"}, '{n:2, s:\"s2\"}}}|'{'{1, \"s1\"}, '{2, \"s2\"}}",
      "2 '{k:1, c:'{'{n:1, s:\"ab\"}, '{n:12, s:\"s2\"}}}"]),
    "processes": ("waits, forks, $monitor, $strobe, assertions and coverage", """
module top;
  part_t a[2], p;
  bit k;
  covergroup cg; coverpoint a[1].c.size() { bins one = {1}; bins two = {2}; bins three = {3}; }
  endgroup
  cg c = new;
  assert property (@(posedge k) p.c.size() == 2) $display("two then"); else $display("not two");
  task automatic held();
    part_t w[2];
    w[0].c.push_back(mk(1));
    fork begin #1 w[1].c.push_back(w[0].c[0]); w[1].c[0].n++; $display("%p", w); end join_none
    #2 $display("%0d", w[1].c.size());
  endtask
  initial begin
    #10 wait (a[1].c.size() == 2);
    $display("two at %0t", $time);
  end
  initial begin
    held();
    $strobe("strobe %p", a[0]); a[0].c.push_back(mk(3));
    #1 $monitor("%0t %p", $time, a[1]);
    #1 k = 1;
    #10 a[1].c.push_back(mk(1)); c.sample();
    #1 a[1].k = 5;
    #1 a[1].c.push_back(mk(2)); p.c = a[1].c; k = 0; c.sample();
    #1 a[1].c[0].n = 9; k = 1;
    #1 $display("%0.2f", c.get_inst_coverage());
    $finish;
  end
endmodule
""", ["'{'{k:0, c:'{'{n:1, s:\"s1\"}}}, '{k:0, c:'{'{n:2, s:\"s1\"}}}}", "1",
      "strobe '{k:0, c:'{'{n:3, s:\"s3\"}}}", "3 '{k:0, c:'{}}", "not two",
      "14 '{k:0, c:'{'{n:1, s:\"s1\"}}}", "15 '{k:5, c:'{'{n:1, s:\"s1\"}}}", "two at 16",
      "16 '{k:5, c:'{'{n:1, s:\"s1\"}, '{n:2, s:\"s2\"}}}", "two then",
      "17 '{k:5, c:'{'{n:9, s:\"s1\"}, '{n:2, s:\"s2\"}}}", "66.67"]),
    "handles": ("objects in such containers, in copies and through many collections", """
module top;
  class box;
    int v; rows_t r;
    function new(int x); v = x; r[1].push_back(mk(x)); endfunction
  endclass
  typedef struct { box h; } cell_t;
  typedef struct { cell_t q[$]; cell_t m[int]; } hold_t;
  hold_t g[2];
  box b;
  int sum;
  initial begin
    for (int i = 0; i < 3000; ++i) begin
      b = new(i);
      g[i % 2].q.push_back('{b});
      g[1 - i % 2].m[i % 7].h = b;
      if (g[i % 2].q.size() > 20) void'(g[i % 2].q.pop_front());
    end
    foreach (g[i]) begin
      foreach (g[i].q[j]) sum += g[i].q[j].h.v + g[i].q[j].h.r[1][0].n;
      $display("%0d %0d %0d %s", sum, g[i].q.size(), g[i].m.num(), g[i].m[3].h.r[1][0].s);
    end
    b = new g[1].q[0].h; b.r[1][0].n = -1; b.r[0].push_back(mk(4));
    $display("%0d %0d %0d", g[1].q[0].h.r[1][0].n, g[1].q[0].h.r[0].size(), b.r[0].size());
  end
endmodule
""", None),
}


def held_objects():
    """What `handles` prints: by the same operations on lists of Python."""
    q, m, total, out = [[], []], [{}, {}], 0, []
    for i in range(3000):
        q[i % 2].append(i)
        m[1 - i % 2][i % 7] = i
        if len(q[i % 2]) > 20:
            q[i % 2].pop(0)
    for i in range(2):
        total += 2 * sum(q[i])
        out.append(f"{total} {len(q[i])} {len(m[i])} s{m[i][3]}")
    return [*out, f"{q[1][0]} 0 1"]


def header(name, what):
    return ["/*", f":name: {name}", f":description: {what}",
            ":tags: 7.6", ":type: simulation", ":lrm: 7.2 7.4 7.5 7.6 7.8 7.10 13.5",
            ":issue: 299", ":oracle: spec", ":spec_check: ai", ":fourstate: yes",
            ":nondeterministic: no",
            f":generator: gen_enclosed_struct_container_matrix.py@{VERSION}",
            ":top_module: top", f":expected_stdout: @{name}.expected", "*/"]


def files():
    out = {}

    def add(name, what, lines, expected):
        out[f"{name}.sv"] = "\n".join(header(name, what) + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"

    for shape in SHAPES:
        for c in CONTAINERS:
            add(f"{PREFIX}{shape}_{c}",
                f"{WORDS[c]} of structures in {SHAPES[shape][0]}, in nine places",
                *source(c, shape))
    for name, (what, text, expected) in SITUATIONS.items():
        add(f"{PREFIX}in_{name}", f"Containers of structures in other types: {what}",
            (KINDS + text.strip("\n")).split("\n"), expected or held_objects())
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT)
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in args.out.glob(PREFIX + "*")} if args.out.exists() else set()
    if args.check:
        wrong = sorted(present ^ wanted.keys())
        wrong += [name for name, text in wanted.items()
                  if name in present and (args.out / name).read_text() != text]
        for name in wrong:
            print(f"{args.out / name} differs from the generator", file=sys.stderr)
        return 1 if wrong else 0
    args.out.mkdir(parents=True, exist_ok=True)
    for name in present - wanted.keys():
        (args.out / name).unlink()
    for name, text in wanted.items():
        (args.out / name).write_text(text)
    print(f"{len(wanted)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
