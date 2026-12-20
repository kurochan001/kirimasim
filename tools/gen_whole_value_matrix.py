#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of whole arrays, structures and containers as values
(7.4.6, 7.6, 11.4.11, 25.9; VALUE_SEMANTICS.md 3.9, 3.14 and 7.4;
SYSTEM_TASKS.md 3.13; TEST_SUITE.md, "P17 M5 matrix").

  tools/gen_whole_value_matrix.py           # writes the files
  tools/gen_whole_value_matrix.py --check   # exit 1 if a file differs

The rules, which a small model of the types computes here:
- a whole value has the same elements wherever it is held, and a copy of it
  does not change with the original;
- == is 0 when one pair of elements differs for certain or the sizes or the
  keys differ, else x when one pair is unknown, else 1; === is 0 or 1;
- ?: with an unknown condition gives a value that both sides have; of two
  arrays of one size, the elements that are equal, and the default value of
  the element type for the others; and the default value of other types;
- an array of bytes gives its characters from the left bound, without bytes
  of value zero, and takes text from the left bound, cut off or filled with
  zero, or of any length when its size is dynamic.

The parts, each covering pairs of axes:
- place: the type x the place that holds the value, with every operation;
- compare: pairs of values with x and z, and of other sizes, by the type;
- initial: the declaration that has an initial value x the type;
- parameter: where a parameter is declared x the type;
- rows: fixed-size arrays in queues and dynamic arrays, by the element;
- text: arrays of bytes in system tasks x their kind, size and place;
- literal: string literals x the kind and size of the array, and the place;
- order: sort, rsort, reverse and shuffle x the type of the elements and the
  place;
- memory: $readmem, $writemem and $fread x the type of the elements and the
  place, and a word that is no value of an enumerated type;
- wake: what reads an array of an interface instance, after each way to change
  the array through a virtual interface;
- once: how often the operands are evaluated, by the place;
- instance: a virtual interface handle that names one instance and another;
- illegal: neighbours that the standard does not allow.
The neighbours that kirimasim refuses are in gen_unsupported_matrix.py.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "values"
PREFIX = "whole_value_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1


# --- Types and their values ----------------------------------------------------------------

def both(results):
    """The equality of an aggregate from those of its parts."""
    results = list(results)
    return "0" if "0" in results else "x" if "x" in results else "1"


class Single:
    """A type whose values are not taken apart."""

    def fill(self, path, value):
        """The statements that give a variable the value, part by part."""
        return [f"{path} = {self.literal(value)};"]

    def equal(self, u, v, case=False):
        return "1" if u == v else "0"


class Int(Single):
    """An integral type. Its value is its bits, the left one first."""

    def __init__(self, width, four=True, signed=False, name=None):
        self.width, self.four, self.signed = width, four, signed
        self.name = name or (("logic" if four else "bit") + (" signed" if signed else "")
                             + (f" [{width - 1}:0]" if width > 1 else ""))

    def spell(self, name):
        return f"{self.name} {name}"

    def value(self, v):
        """The value from an int, or from bits that are filled up with zeros."""
        if isinstance(v, str):
            return v.rjust(self.width, "0")
        return f"{v % 2**self.width:0{self.width}b}"

    def literal(self, value):
        if set(value) - set("01"):
            return f"{self.width}'b{value}"
        number = int(value, 2)
        return str(number - 2**self.width if self.signed and value[0] == "1" else number)

    def show(self, path, depth=0):
        return f'$write(" %b", {path});'

    def text(self, value):
        return " " + value

    def equal(self, u, v, case=False):
        if case:
            return "1" if u == v else "0"
        if any(a != b and a in "01" and b in "01" for a, b in zip(u, v)):
            return "0"
        return "x" if set(u + v) - set("01") else "1"

    def default(self):
        return ("x" if self.four else "0") * self.width


class Real(Single):
    def spell(self, name):
        return f"real {name}"

    def value(self, v):
        return float(v)

    def literal(self, value):
        return f"{value:.3f}"

    def show(self, path, depth=0):
        return f'$write(" %0.3f", {path});'

    def text(self, value):
        return f" {value:.3f}"

    def default(self):
        return 0.0


class Str(Single):
    def spell(self, name):
        return f"string {name}"

    def value(self, v):
        return v

    def literal(self, value):
        return f'"{value}"'

    def show(self, path, depth=0):
        return f'$write(" <%s>", {path});'

    def text(self, value):
        return f" <{value}>"

    def default(self):
        return ""


class Obj(Single):
    """A class handle: the number of an object, or None."""

    def spell(self, name):
        return f"item {name}"

    def value(self, v):
        return v

    def literal(self, value):
        return "null" if value is None else f"items[{value}]"

    def show(self, path, depth=0):
        return f'if ({path} == null) $write(" null"); else $write(" %0d", {path}.id);'

    def text(self, value):
        return " null" if value is None else f" {value}"

    def default(self):
        return None


class Items:
    """An array; its value is a list."""

    def __init__(self, element):
        self.element = element

    def value(self, v):
        return [self.element.value(e) for e in v]

    def literal(self, value):
        return "'{" + ", ".join(self.element.literal(v) for v in value) + "}" if value else "{}"

    def equal(self, u, v, case=False):
        if len(u) != len(v):
            return "0"
        return both(self.element.equal(a, b, case) for a, b in zip(u, v))


class Fixed(Items):
    def __init__(self, element, left, right):
        super().__init__(element)
        self.left, self.right = left, right
        self.count = abs(left - right) + 1

    def spell(self, name):
        return self.element.spell(f"{name}[{self.left}:{self.right}]")

    def indices(self):
        step = 1 if self.left <= self.right else -1
        return range(self.left, self.right + step, step)

    def fill(self, path, value):
        return [line for i, v in zip(self.indices(), value)
                for line in self.element.fill(f"{path}[{i}]", v)]

    def show(self, path, depth=0):
        i, up = f"i{depth}", self.left <= self.right
        return (f"for (int {i} = {self.left}; {i} {'<=' if up else '>='} {self.right}; "
                f"{i}{'++' if up else '--'}) begin "
                f"{self.element.show(f'{path}[{i}]', depth + 1)} end")

    def text(self, value):
        return "".join(self.element.text(v) for v in value)

    def default(self):
        return [self.element.default() for _ in range(self.count)]


class Sized(Items):
    """A dynamic array, or a queue with or without a bound."""

    def __init__(self, element, dimension="$"):
        super().__init__(element)
        self.dimension = dimension

    def spell(self, name):
        return self.element.spell(f"{name}[{self.dimension}]")

    def fill(self, path, value):
        if not self.dimension:
            return [f"{path} = new[{len(value)}];", *(
                line for i, v in enumerate(value)
                for line in self.element.fill(f"{path}[{i}]", v))]
        lines = [f"{path}.delete();"]
        for v in value:
            if isinstance(self.element, Rec):
                lines.append(f"begin automatic {self.element.spell('e')} = "
                             f"{self.element.literal(v)}; {path}.push_back(e); end")
            else:
                lines.append(f"{path}.push_back({self.element.literal(v)});")
        return lines

    def show(self, path, depth=0):
        i = f"i{depth}"
        return (f'$write(" #%0d", {path}.size()); for (int {i} = 0; {i} < {path}.size(); {i}++) '
                f"begin {self.element.show(f'{path}[{i}]', depth + 1)} end")

    def text(self, value):
        return f" #{len(value)}" + "".join(self.element.text(v) for v in value)

    def default(self):
        return []


class Assoc(Items):
    """An associative array; its value is a dictionary by key."""

    def __init__(self, element, key):
        super().__init__(element)
        self.key = key

    def spell(self, name):
        return self.element.spell(f"{name}[{self.key}]")

    def value(self, v):
        return {k: self.element.value(e) for k, e in v.items()}

    def index(self, key):
        return f'"{key}"' if self.key == "string" else str(key)

    def fill(self, path, value):
        # Not in the order of the keys.
        return [f"{path}.delete();", *(
            f"{path}[{self.index(k)}] = {self.element.literal(value[k])};"
            for k in sorted(value, reverse=True))]

    def show(self, path, depth=0):
        form = "%s" if self.key == "string" else "%0d"
        return (f'$write(" #%0d", {path}.size()); foreach ({path}[k]) begin '
                f'$write(" {form}:", k); {self.element.show(f"{path}[k]", depth)} end')

    def text(self, value):
        return f" #{len(value)}" + "".join(
            f" {k}:{self.element.text(value[k])}" for k in sorted(value))

    def equal(self, u, v, case=False):
        if set(u) != set(v):
            return "0"
        return both(self.element.equal(u[k], v[k], case) for k in u)

    def default(self):
        return {}


class Rec:
    """An unpacked structure; its value is the list of its members'."""

    def __init__(self, name, *members):
        # A member is its name, its type and the initial value, if it has one.
        self.name = name
        self.members = [(m[0], m[1], m[1].value(m[2]) if len(m) > 2 else None) for m in members]

    def declare(self):
        return "typedef struct { " + " ".join(
            t.spell(m) + (";" if init is None else f" = {t.literal(init)};")
            for m, t, init in self.members) + f" }} {self.name};"

    def spell(self, name):
        return f"{self.name} {name}"

    def value(self, v):
        return [t.value(e) for (_, t, _), e in zip(self.members, v)]

    def literal(self, value):
        return ("'{" + ", ".join(f"{m}: {t.literal(v)}"
                                 for (m, t, _), v in zip(self.members, value)) + "}")

    def fill(self, path, value):
        return [line for (m, t, _), v in zip(self.members, value)
                for line in t.fill(f"{path}.{m}", v)]

    def show(self, path, depth=0):
        return " ".join(t.show(f"{path}.{m}", depth) for m, t, _ in self.members)

    def text(self, value):
        return "".join(t.text(v) for (_, t, _), v in zip(self.members, value))

    def equal(self, u, v, case=False):
        return both(t.equal(a, b, case) for (_, t, _), a, b in zip(self.members, u, v))

    def default(self):
        return [t.default() if init is None else init for _, t, init in self.members]


def merged(t, u, v):
    """The value of x ? u : v (11.4.11)."""
    if t.equal(u, v) == "1":
        return u
    if isinstance(t, (Fixed, Sized)) and len(u) == len(v):
        return [a if t.element.equal(a, b) == "1" else t.element.default() for a, b in zip(u, v)]
    return t.default()


BYTE = Int(8, False, True, "byte")
INT = Int(32, False, True, "int")
NIB = Int(4)
REC = Rec("rec_t", ("k", NIB), ("s", Str()), ("n", INT))
PAIR = Rec("pair_t", ("k", NIB), ("n", INT))
INIT = Rec("init_t", ("k", NIB, 5), ("s", Str()), ("n", INT, 9))
LIST = Rec("list_t", ("k", NIB), ("d", Fixed(BYTE, 0, 1)))
HELD = Rec("held_t", ("n", INT), ("q", Sized(INT)))
DEEP = Rec("deep_t", ("p", PAIR), ("l", LIST), ("w", Fixed(Int(65), 1, 0)))

# name: the type, and values a, b (which differs from a in one place) and x
# (with x or z where the type has them).
TYPES = {
    "bytes": (Fixed(BYTE, 0, 2), [1, -2, 3], [1, -2, 4], None),
    "bits2d": (Fixed(Fixed(Int(5), 0, 1), 2, 1), [[1, 2], [3, 4]], [[1, 2], [3, 5]],
               [[1, 2], [3, "1x0z1"]]),
    "wide": (Fixed(Int(65, True, True), -1, -3), [1, -2, 3], [1, -2, 4], [1, "x" * 65, 3]),
    "strings": (Fixed(Str(), 0, 1), ["ab", "c"], ["ab", "d"], None),
    "reals": (Fixed(Real(), 0, 1), [1.5, 2], [1.5, 2.25], None),
    "handles": (Fixed(Obj(), 1, 0), [0, None], [0, 1], None),
    "record": (REC, [1, "ab", 7], [1, "ab", 8], ["x1", "ab", 7]),
    "deep": (DEEP, [[1, 2], [3, [4, 5]], [6, 7]], [[1, 2], [3, [4, 6]], [6, 7]],
             [[1, 2], [3, [4, 5]], [6, "z" * 65]]),
    "records": (Fixed(PAIR, 0, 1), [[1, 2], [3, 4]], [[1, 2], [3, 5]], [[1, 2], ["1z1", 4]]),
    "queue": (Sized(INT), [1, 2, 3], [1, 2, 4], None),
    "bounded": (Sized(Int(8), "$:3"), [1, 2], [1, 3], [1, "x" * 8]),
    "dynamic": (Sized(NIB, ""), [1, 2, 3], [1, 2], [1, "zzzz", 3]),
    "nested": (Sized(Sized(INT, "")), [[1, 2], [3]], [[1, 2], [4]], None),
    "rows": (Sized(Fixed(BYTE, 0, 1), ""), [[1, 2], [3, 4]], [[1, 2], [3, 5]], None),
    "row_queue": (Sized(Fixed(NIB, 2, 1)), [[1, 2], [3, 4]], [[1, 2], [3, 5]],
                  [[1, 2], [3, "xxxx"]]),
    "record_queue": (Sized(INIT), [[1, "a", 2], [2, "b", 3]], [[1, "a", 2], [2, "c", 3]],
                     [[1, "a", 2], ["1x", "b", 3]]),
    "queues": (Fixed(Sized(INT), 0, 1), [[1, 2], [3]], [[1, 2], []], None),
    "map": (Assoc(NIB, "string"), {"a": 1, "b": 2}, {"a": 1, "b": 3}, {"a": 1, "b": "1x"}),
    "record_map": (Assoc(PAIR, "int"), {1: [1, 2], -1: [3, 4]}, {1: [1, 2], -1: [3, 5]},
                   {1: [1, 2], -1: ["xxxx", 4]}),
    "holder": (HELD, [1, [2, 3]], [1, [2]], None),
}


def values(name):
    t, a, b, x = TYPES[name]
    return t, t.value(a), t.value(b), t.value(b if x is None else x)


def records(t):
    """The structure types that a type is made of, the inner ones first."""
    if isinstance(t, Rec):
        inner = [r for _, m, _ in t.members for r in records(m)]
        return inner + [t]
    return records(t.element) if isinstance(t, Items) else []


def declarations(t):
    seen, lines = set(), []
    for r in records(t):
        if r.name not in seen:
            seen.add(r.name)
            lines.append(r.declare())
    leaf = t
    while isinstance(leaf, Items):
        leaf = leaf.element
    if isinstance(leaf, Obj):
        lines.append("class item; int id; function new(int n); id = n; endfunction endclass")
        lines.append("item items[2];")
    return [*lines, f"typedef {t.spell('T')};"]


def has_objects(t):
    while isinstance(t, Items):
        t = t.element
    return isinstance(t, Obj)


class Design:
    """One test: its lines and what they print."""

    def __init__(self, name, title, clauses):
        self.name, self.title, self.clauses = name, title, clauses
        self.package, self.before, self.items, self.lines = [], [], [], []
        self.expected = []
        self.warnings = None  # If they are judged: those at the marks «», in order.
        self.error = None  # The run-time error of the statement with the mark «».

    def add(self, *lines):
        self.lines += lines

    def say(self, label, form, arguments, text):
        self.add(f'$display("{label} {form}", {arguments});')
        self.expected.append(f"{label} {text}")

    def show(self, label, t, value):
        """Prints the plain variable r, part by part."""
        self.add(f'show("{label}");')
        self.expected.append(label + t.text(value))

    def body(self):
        package = ["package p;", *(f"  {x}" for x in self.package), "endpackage"]
        module = ["module top;", "  import p::*;", *(f"  {x}" for x in self.items),
                  "  initial begin", *(f"    {x}" for x in self.lines), "  end", "endmodule"]
        return package + self.before + module


def show_task(t):
    return ["task automatic show(string what);", '  $write("%s", what);', f"  {t.show('r')}",
            "  $display;", "endtask"]


# --- The place that holds the value -------------------------------------------------------

# name: what it is, lines of the package, of the module, statements before the
# others, and the expression. The interface has the members that are named.
PLACES = {
    "variable": ("a variable", [], ["T g;"], [], "g"),
    "automatic": ("an automatic variable", [], [], ["automatic T g;"], "g"),
    "property": ("a class property", ["class box; T v; endclass"], ["box o = new;"], [], "o.v"),
    "static_property": ("a static class property", ["class box; static T v; endclass"], [], [],
                        "box::v"),
    "this": ("a property in a method of its class", [], [], [], "v"),
    "member": ("a member of a structure held by an object",
               ["typedef struct { int h; T v; } frame_t;", "class box; frame_t f; endclass"],
               ["box o = new;"], [], "o.f.v"),
    "chain": ("a property of an object held by an object",
              ["class box; T v; endclass", "class shelf; box c = new; endclass"],
              ["shelf o = new;"], [], "o.c.v"),
    "property_element": ("an element of an array held by an object",
                         ["class box; T v[2]; endclass"], ["box o = new;", "int i = 1;"], [],
                         "o.v[i]"),
    "interface": ("a member of a virtual interface", ["T v;"],
                  ["bus u();", "virtual bus o = u;"], [], "o.v"),
    "interface_member": ("a member of a structure reached through a virtual interface",
                         ["struct { int h; T v; } f;"], ["bus u();", "virtual bus o = u;"], [],
                         "o.f.v"),
    "interface_element": ("an element of an array reached through a virtual interface",
                          ["T v[2];"], ["bus u();", "virtual bus o = u;", "int i = 1;"], [],
                          "o.v[i]"),
    "interface_property": ("a member of a virtual interface held by an object", ["T v;"],
                           ["bus u();", "class box; virtual bus h; endclass", "box o = new;"],
                           ["o.h = u;"], "o.h.v"),
    "queue_element": ("an element of a queue", [], ["T g[$];", "int i = 1;"],
                      ["g.push_back(a);", "g.push_back(a);"], "g[i]"),
    "map_element": ("an element of an associative array", [], ["T g[string];"], [], 'g["k"]'),
    "array_element": ("an element of a fixed-size array", [], ["T g[2];", "int i = 1;"], [],
                      "g[i]"),
}
HELD_BY_OBJECT = {"property", "this", "member", "chain", "property_element"}
IN_AGGREGATE = {"member", "property_element", "interface_member", "interface_element",
                "queue_element", "array_element"}


def refused(t, place):
    """Whether the place cannot hold the type yet (gen_unsupported_matrix.py)."""
    row = (isinstance(t, Fixed) and isinstance(t.element, Int))
    container = isinstance(t, (Sized, Assoc))
    if isinstance(t, Fixed) and place in ("queue_element", "map_element"):
        return place == "map_element" or not row
    if t in (LIST, DEEP, HELD) and place in ("queue_element", "map_element"):
        return True  # Structures with arrays or containers in containers.
    return container and isinstance(t.element, Rec) and place in IN_AGGREGATE


def takes(t, place, operation):
    """Whether the type has the operation in this place."""
    record_container = isinstance(t, (Sized, Assoc)) and isinstance(t.element, Rec)
    container = isinstance(t, (Sized, Assoc))
    if operation == "nonblocking":
        # Not for automatic variables and elements of dynamically sized arrays
        # (10.4.2), and not yet for what an object holds.
        return (place not in HELD_BY_OBJECT | {"automatic", "queue_element", "map_element"}
                and not record_container)
    if operation == "reference":
        if place == "queue_element" and isinstance(t, Fixed):
            return False
        if place not in HELD_BY_OBJECT:
            return True
        return container and not record_container and place not in IN_AGGREGATE
    if operation == "result":
        return not record_container
    if operation in ("literal", "printed"):
        return not isinstance(t, Assoc)
    return True


def operations(d, t, at, a, b, x, place):
    """Every operation on the value at the place `at`; r takes the results."""
    d.add(f"{at} = a; r = {at};")
    d.show("whole", t, a)
    d.add(f"{at} = b;")
    d.show("kept", t, a)
    d.add(f"r = {at};")
    d.show("again", t, b)
    d.add(f"{at} = {at}; r = {at};")
    d.show("itself", t, b)
    d.add(*t.fill(at, a), f"r = {at};")
    d.show("parts", t, a)
    d.add(f'{at} = b; $write("leaves"); {t.show(at)} $display;')
    d.expected.append("leaves" + t.text(b))
    if takes(t, place, "literal"):
        d.add(f"{at} = {t.literal(x)}; r = {at};")
        d.show("literal", t, x)
        d.say("equals literal", "%b", f"{at} == T'({t.literal(b)})", t.equal(x, b))
    d.add(f"{at} = a;")
    eq, inverse = t.equal, {"0": "1", "1": "0", "x": "x"}
    d.say("equal", "%b%b%b%b", f"{at} == a, {at} == b, {at} == x, b == {at}",
          eq(a, a) + eq(a, b) + eq(a, x) + eq(b, a))
    d.say("unequal", "%b%b%b", f"{at} != a, {at} != b, {at} != x",
          inverse[eq(a, a)] + inverse[eq(a, b)] + inverse[eq(a, x)])
    d.add(f"{at} = x;")
    d.say("case", "%b%b%b%b", f"{at} === a, x === {at}, {at} !== x, {at} !== b",
          eq(x, a, True) + eq(x, x, True) + inverse[eq(x, x, True)] + inverse[eq(x, b, True)])
    d.add(f"{at} = a; c = 1; r = c ? {at} : b;")
    d.show("first", t, a)
    d.add(f"c = 0; r = c ? b : {at};")
    d.show("second", t, a)
    d.add(f"c = 1'bx; r = c ? {at} : b;")
    d.show("either", t, merged(t, a, b))
    d.add(f"r = c ? a : {at};")
    d.show("both", t, a)
    d.add(f"{at} = c ? a : x; r = {at};")
    d.show("into", t, merged(t, a, x))
    d.add(f"{at} = a; take({at});")
    d.show("input", t, a)
    d.add(f"give({at}); r = {at};")
    d.show("output", t, b)
    d.add(f"swap({at});")
    d.show("inout before", t, b)
    d.add(f"r = {at};")
    d.show("inout after", t, a)
    if takes(t, place, "reference"):
        d.add(f"{at} = b; look({at});")
        d.show("const ref", t, b)
        d.add(f"refer({at});")
        d.show("ref before", t, b)
        d.add(f"r = {at};")
        d.show("ref after", t, a)
    d.add(f"begin automatic T q = {at}; {at} = b; r = q; end")
    d.show("initial", t, a)
    if takes(t, place, "result"):
        d.add(f"{at} = same(a); r = same({at});")
        d.show("result", t, a)
    if takes(t, place, "printed"):
        d.add(f"{at} = b; r = b;")
        d.say("printed", "%b", f'$sformatf("%p", {at}) == $sformatf("%p", r)', "1")
    if takes(t, place, "nonblocking"):
        d.add(f"{at} = a; {at} <= b; r = {at};")
        d.show("scheduled", t, a)
        d.add(f"#1 r = {at};")
        d.show("updated", t, b)


def helpers(t, place="variable"):
    """The functions that take the value as an argument, and the variables."""
    lines = ["T a, b, x, r;", "logic c;", *show_task(t),
             "function automatic void take(input T q); r = q; endfunction",
             "function automatic void give(output T q); q = b; endfunction",
             "function automatic void swap(inout T q); r = q; q = a; endfunction"]
    if takes(t, place, "result"):
        lines.append("function automatic T same(input T q); return q; endfunction")
    if takes(t, place, "reference"):
        lines += ["function automatic void look(const ref T q); r = q; endfunction",
                  "function automatic void refer(ref T q); r = q; q = a; endfunction"]
    return lines


def place_files():
    for type_name in TYPES:
        t, a, b, x = values(type_name)
        for place, (title, first, items, before, at) in PLACES.items():
            if refused(t, place):
                continue
            d = Design(f"{type_name}_{place}", f"a whole value of type {type_name} in {title}",
                       "7.4.6 7.6 11.4.11" + (" 25.9" if "interface" in place else "")
                       + (" 8.4" if place in HELD_BY_OBJECT else ""))
            virtual = place.startswith("interface")
            d.package = declarations(t) + helpers(t, place) + ([] if virtual else first)
            if virtual:
                d.before = ["interface bus;", "  import p::*;", *(f"  {m}" for m in first),
                            "endinterface"]
            made = ["items[0] = new(0); items[1] = new(1);"] if has_objects(t) else []
            sources = [*made, *t.fill("a", a), *t.fill("b", b), *t.fill("x", x)]
            if place == "this":
                d.add(*sources)
                kept, d.lines = d.lines, []
                operations(d, t, at, a, b, x, place)
                d.items = ["class box;", "  T v;", "  task run();",
                           *(f"    {line}" for line in d.lines), "  endtask", "endclass",
                           "box o = new;"]
                d.lines = [*kept, "o.run();"]
            else:
                d.items = list(items)
                d.add(*(line for line in before if line.startswith("automatic")), *sources,
                      *(line for line in before if not line.startswith("automatic")))
                operations(d, t, at, a, b, x, place)
            yield d


# --- Pairs of values ----------------------------------------------------------------------

# More values than a, b and x: of other sizes, and with other unknown bits.
MORE = {
    "bytes": [[1, -2, 0]],
    "bits2d": [[["x1", 2], [3, 4]], [["x1", 2], [3, 5]]],
    "wide": [["z" + "0" * 64, -2, 3]],
    "handles": [[None, None]],
    "record": [["x1", "ab", 8], ["x1", "", 7]],
    "records": [[["1x", 2], [4, 4]]],
    "queue": [[], [1, 2], [1, 2, 3, 4]],
    "bounded": [[], ["1x", 2], [1]],
    "dynamic": [[], ["x1", 2, 3]],
    "nested": [[], [[1, 2]], [[1, 2], []], [[1], [2, 3]]],
    "rows": [[], [[1, 2]]],
    "row_queue": [[], [[1, "1x"], [3, 4]]],
    "record_queue": [[], [[1, "a", 2]], [["1x", "b", 2], [2, "b", 3]]],
    "queues": [[[], []], [[1], [2, 3]]],
    "map": [{}, {"a": 1}, {"a": 1, "c": 2}, {"a": "1x", "c": 2}],
    "record_map": [{}, {1: [1, 2]}, {1: [1, 2], 2: [3, 4]}],
    "holder": [[1, []], [2, [2, 3]]],
}


def compare_files():
    for name in TYPES:
        t, a, b, x = values(name)
        every = [a, b, *([] if TYPES[name][3] is None else [x]),
                 *(t.value(v) for v in MORE.get(name, []))]
        d = Design(f"compare_{name}", f"pairs of values of type {name}, compared and as the "
                   "operands of ?: with an unknown condition", "7.4.6 11.4.5 11.4.11")
        d.package = [*declarations(t), "T r;", "logic c = 1'bx;", *show_task(t),
                     "class box; T v; endclass"]
        d.before = ["interface bus;", "  import p::*;", "  T v;", "endinterface"]
        d.items = [*(f"T v{i};" for i in range(len(every))), "box l = new;", "bus u();",
                   "virtual bus h = u;"]
        if has_objects(t):
            d.add("items[0] = new(0); items[1] = new(1);")
        for i, v in enumerate(every):
            d.add(*t.fill(f"v{i}", v))
        inverse = {"0": "1", "1": "0", "x": "x"}
        for i, u in enumerate(every):
            d.add(f"l.v = v{i};")
            for j, v in enumerate(every):
                # The left value in an object and the right one in an interface.
                eq, same = t.equal(u, v), t.equal(u, v, True)
                d.add(f"h.v = v{j};")
                d.say(f"{i}{j}", "%b%b%b%b", "l.v == h.v, l.v != h.v, l.v === h.v, l.v !== h.v",
                      eq + inverse[eq] + same + inverse[same])
                d.add("r = c ? l.v : h.v;")
                d.show(f"{i}?{j}", t, merged(t, u, v))
        yield d


# --- Initial values and parameters --------------------------------------------------------

def initial_files():
    for name in TYPES:
        t, a, b, _ = values(name)
        if isinstance(t, Assoc) or has_objects(t):
            continue
        d = Design(f"initial_{name}", f"declarations with an initial value of type {name}",
                   "6.8 8.8 10.5")
        one, two = t.literal(a), t.literal(b)
        constant = isinstance(t, Fixed) and not isinstance(t.element, Sized) or t in (REC, DEEP)
        d.package = [*declarations(t), "T r;", *show_task(t), f"T shared = {one};",
                     "class box;", f"  T v = {one};", f"  const T k = {two};",
                     f"  static T g = {one};", "  T copy = v;", "endclass"]
        d.before = ["interface bus;", "  import p::*;", f"  T v = {two};", "endinterface"]
        d.items = [f"T g = {one};", "T h = g;", "box o = new;", "bus u();",
                   "virtual bus w = u;",
                   "task automatic local_values();",
                   f"  T n = {two};", "  T m = n;", f"  static T s = {one};",
                   '  r = n; show("automatic"); n = s; r = m; show("copy of it");',
                   '  r = s; show("static"); s = m;',
                   f"  for (int i = 0; i < 2; i++) begin automatic T e = {one}; r = e; "
                   'show("in a loop"); e = m; end',
                   "endtask"]
        for label, path, value in (("variable", "g", a), ("from a variable", "h", a),
                                   ("package", "shared", a), ("property", "o.v", a),
                                   ("const property", "o.k", b), ("static property", "box::g", a),
                                   ("from a property", "o.copy", a), ("interface", "w.v", b)):
            d.add(f"r = {path};")
            d.show(label, t, value)
        for again in range(2):
            d.add("local_values();")
            for label, value in (("automatic", b), ("copy of it", b),
                                 ("static", b if again else a), ("in a loop", a),
                                 ("in a loop", a)):
                d.expected.append(label + t.text(value))
        if constant:
            d.items.insert(0, f"localparam T P = {two};")
            d.items.insert(1, "T q = P;")
            d.add("r = q;")
            d.show("from a parameter", t, b)
        yield d


def parameter_files():
    for name in ("bytes", "bits2d", "wide", "strings", "reals", "record", "deep", "records"):
        t, a, b, x = values(name)
        one, two = t.literal(a), t.literal(b)
        d = Design(f"parameter_{name}", f"parameters of type {name} as whole values and at an "
                   "index", "6.20 7.4.6")
        d.package = [*declarations(t), "T r;", "logic c;", *show_task(t),
                     f"parameter T shared = {one};",
                     f"class box #(parameter T P = {one}); static function T get(); return P; "
                     "endfunction endclass",
                     "function automatic void take(input T q); r = q; endfunction"]
        d.before = [f"module leaf #(parameter T P = {one})(output bit same);", "  import p::*;",
                    "  T v = P;", f"  assign same = v == P && P === T'({one});", "endmodule"]
        d.before.insert(0, "import p::*;")
        d.items = [f"localparam T L = {two};", "bit s0, s1;", "leaf u0(s0);",
                   "leaf #(.P(L)) u1(s1);", "T v;", "int i;"]
        d.add("r = L;")
        d.show("localparam", t, b)
        d.add("r = shared;")
        d.show("package", t, a)
        d.add("r = box#()::get();")
        d.show("class", t, a)
        d.add("take(L);")
        d.show("argument", t, b)
        d.add("v = shared;")
        d.say("equal", "%b%b%b", "v == shared, shared == L, L === shared",
              t.equal(a, a) + t.equal(a, b) + t.equal(b, a, True))
        d.add("c = 1'bx; r = c ? shared : L;")
        d.show("either", t, merged(t, a, b))
        d.add("#1;")
        d.say("instances", "%b%b", "s0, s1", "10")
        if isinstance(t, Fixed):
            part = t.element
            d.add(f"foreach (L[j]) begin i = j; $write(\"index %0d\", i); "
                  f"{part.show('L[i]', 5)} $display; end")
            d.expected += [f"index {i}" + part.text(v) for i, v in zip(t.indices(), b)]
            whole = isinstance(part, (Fixed, Rec))
            if whole:
                d.package += [f"typedef {part.spell('part_t')};"]
                d.items.append("part_t e;")
                d.add(f"i = {t.left}; e = L[i]; $write(\"element\"); {part.show('e', 5)} "
                      "$display;")
                d.expected.append("element" + part.text(b[0]))
                d.say("elements", "%b%b", "L[i] == shared[i], e == L[i]",
                      part.equal(a[0], b[0]) + part.equal(b[0], b[0]))
        yield d


# --- Fixed-size arrays in queues and dynamic arrays ------------------------------------------

def rows_files():
    for name, element, left, right, raw in (
            ("bytes", BYTE, 0, 1, [[1, -2], [3, 4], [-5, 6]]),
            ("nibbles", NIB, 2, 0, [[1, 2, 3], ["1x0z", 5, 6], [7, 8, "zzzz"]]),
            ("bits", Int(1, False), 0, 4, [[1, 0, 1, 1, 0], [0] * 5, [1] * 5]),
            ("wide", Int(65, True, True), -1, -2, [[1, -2], ["x" * 65, 3], [-4, 5]]),
            ("single", INT, 3, 3, [[1], [-2], [3]]),
            ("long", Int(8), 0, 16, [list(range(17)), list(range(20, 37)), [7] * 17])):
        row = Fixed(element, left, right)
        v = [row.value(e) for e in raw]
        for kind, dimension in (("dynamic", ""), ("queue", "$"), ("bounded", "$:4")):
            t = Sized(row, dimension)
            d = Design(f"rows_{name}_{kind}", "fixed-size arrays as the elements of a "
                       + ("dynamic array" if not dimension else "queue"), "7.4.6 7.5 7.6 7.10")
            d.package = [f"typedef {row.spell('R')};", f"typedef {t.spell('T')};",
                         f"typedef R list_t[$];", "T r;", *show_task(t),
                         "function automatic R first(input T q); return q[0]; endfunction",
                         "function automatic void give(output R q); q = "
                         f"{row.literal(v[2])}; endfunction",
                         "function automatic void turn(inout R q); R z; z = q; "
                         "foreach (q[i]) q[i] = z[$left(z) + $right(z) - i]; endfunction"]
            d.items = ["T g, h;", "R e, f;", "list_t l;", "int i;", "int n;"]
            now = [v[0], v[1]]
            d.add(f"e = {row.literal(v[0])}; f = {row.literal(v[1])};")
            if dimension:
                d.add("g.push_back(e); g.push_back(f); r = g;")
            else:
                d.add("g = new[2]; g[0] = e; g[1] = f; r = g;")
            d.show("made", t, now)
            d.add("i = 1; e = g[i]; g[0] = e; r = g;")
            now = [v[1], v[1]]
            d.show("row to row", t, now)
            d.say("rows", "%b%b%b%b", "g[0] == g[1], g[0] === f, g[1] != g[0], g[0] == first(g)",
                  row.equal(v[1], v[1]) + "1" + {"1": "0", "x": "x"}[row.equal(v[1], v[1])]
                  + row.equal(v[1], v[1]))
            d.add(f"give(g[i]); turn(g[0]); r = g;")
            now = [v[1][::-1], v[2]]
            d.show("arguments", t, now)
            d.add("h = g; h[0] = h[1]; r = g;")
            d.show("copy", t, now)
            d.add("r = h;")
            d.show("its change", t, [v[2], v[2]])
            d.add(f"e = {row.literal(v[0])}; g[0][{right}] = e[{left}]; r = g;")
            now = [[*now[0][:-1], v[0][0]], now[1]]
            d.show("one element", t, now)
            if dimension:
                d.add("g.push_front(e); g.insert(1, f); r = g;")
                now = [v[0], v[1], *now]
                d.show("inserted", t, now)
                d.add("e = g.pop_back(); g[0] = e; f = g.pop_front(); g.push_back(f); r = g;")
                now = [*now[1:3], v[2]]
                d.show("popped", t, now)
                d.add("g.delete(0); r = g;")
                now = now[1:]
                d.show("deleted", t, now)
                d.add("g = {g, e, g[0]}; r = g;")
                now = [*now, v[2], now[0]]
                d.show("joined", t, now)
            else:
                d.add("g = new[4](g); r = g;")
                now = [*now, row.default(), row.default()]
                d.show("resized", t, now)
                d.add("g = '{g[1], e}; r = g;")
                now = [now[1], v[0]]
                d.show("pattern", t, now)
            d.add(f"l = g; l.push_back({row.literal(v[1])}); h = l; r = h;")
            d.show("other kind", t, [*now, v[1]])
            d.say("sizes", "%b%b", "g == h, h != g", "01")
            d.add('n = 0; foreach (g[k, m]) n += k + 1; $display("visited %0d", n);')
            d.expected.append(f"visited {sum((k + 1) * row.count for k in range(len(now)))}")
            d.add(f"e = {row.literal(v[0])};")
            d.say("inside", "%b", f"{element.width}'(e[{left}]) inside {{g[0], g[1]}}",
                  inside(element, v[0][0], [*now[0], *now[1]]))
            yield d


def inside(element, value, members):
    """Whether a value is one of a set, whose z and x bits match any bit."""
    best = "0"
    for m in members:
        pairs = [(a, b) for a, b in zip(value, m) if b in "01"]
        if any(a in "01" and a != b for a, b in pairs):
            continue
        if all(a == b for a, b in pairs):
            return "1"
        best = "x"
    return best


# --- Arrays of bytes as text --------------------------------------------------------------

def characters(value):
    """What an array of bytes is as text: without the bytes of value zero."""
    return "".join(chr(b) for b in value if b)


def stored(text, count):
    """What an array of this size takes from a text; any size for None."""
    data = [ord(c) for c in text]
    return data if count is None else (data + [0] * count)[:count]


# name: the dimension after the name, and the size (None when it is dynamic).
ARRAYS = {"up": ("[0:4]", 5), "down": ("[4:0]", 5), "offset": ("[-2:2]", 5), "one": ("[1]", 1),
          "dynamic": ("[]", None), "queue": ("[$]", None)}
# name: lines of the package, of the module, statements before, and the place.
TEXT_PLACES = {
    "variable": ([], ["T g;"], [], "g"),
    "property": (["class box; T v; endclass"], ["box o = new;"], [], "o.v"),
    "member": (["typedef struct { int n; T v; } rec_t;"], ["rec_t m;"], [], "m.v"),
    "interface": (["T v;"], ["bus u();", "virtual bus o = u;"], [], "o.v"),
    "row": ([], ["T d[];", "int i = 1;"], ["d = new[2];"], "d[i]"),
}


def hexes(data):
    return f"#{len(data)}" + "".join(f" {b:02x}" for b in data)


def text_design(name, title, clauses, array, place):
    """The array's type as T, the place, and a task that prints plain r."""
    dimension, count = ARRAYS[array]
    package, items, before, at = TEXT_PLACES[place]
    d = Design(name, title, clauses)
    d.package = [f"typedef byte T{dimension};", "T r;", "task show(string what);",
                 '  $write("%s #%0d", what, $size(r));',
                 "  foreach (r[i]) $write(\" %h\", r[i]);", "  $display;", "endtask"]
    if place == "interface":
        d.before = ["interface bus;", "  import p::*;", "  T v;", "endinterface"]
    else:
        d.package += package
    d.items = [*items, "string s;", "int n, k;"]
    d.add(*before)
    return d, count, at


def text_files():
    for array in ARRAYS:
        for place in TEXT_PLACES:
            if place == "row" and ARRAYS[array][1] is None:
                continue
            d, count, at = text_design(
                f"text_{array}_{place}", "an array of bytes as text in system tasks and "
                "functions", "21.2.1.7 21.3.3 21.3.4.3", array, place)

            def show(label, text):
                d.add(f"r = {at}; show(\"{label}\");")
                d.expected.append(f"{label} {hexes(stored(text, count))}")

            # As a target: text that is shorter, as long and longer.
            for text in ("ab", "abcde", "abcdefg", ""):
                d.add(f's = "{text}"; $swrite({at}, "%s", s);')
                show(f"swrite {len(text)}", text)
            d.add(f'$sformat({at}, "%0d-%s", 42, "x");')
            show("sformat", "42-x")
            got = characters(stored("42-x", count))
            # As a source: %s, no specifier, a format known only at run time.
            d.say("percent s", "<%s>", at, f"<{got}>")
            d.add(f'$display("no specifier ", {at}, "|");')
            d.expected.append(f"no specifier {got}|")
            d.add('s = "run time <%s>";')
            d.add(f"$display(\"%s\", $sformatf(s, {at}));")
            d.expected.append(f"run time <{got}>")
            d.say("wide", "<%8s>", at, f"<{got:>8}>")
            d.add(f"s = {'string'}'({at}); $display(\"cast <%s>\", s);")
            d.expected.append(f"cast <{got}>")
            # Bytes of value zero inside and in front.
            zeros = [0, 65, 0, 66, 0][:count or 5]
            if count is None:
                d.add(f"{at} = '{{{', '.join(map(str, zeros))}}};")
            else:
                d.add(f"{at} = '{{{', '.join(map(str, zeros))}}};")
            d.say("zeros", "<%s>%0d", f"{at}, $size({at})", f"<{characters(zeros)}>{len(zeros)}")
            # As the input, the format and a target of $sscanf.
            d.add(f'$swrite({at}, "7 8");')
            got = characters(stored("7 8", count))
            d.add(f'n = 0; k = 0; n = $sscanf({at}, "%d %d", k, n); '
                  '$display("scanned %0d %0d", k, n);')
            d.expected.append("scanned 7 " + ("2" if len(got) == 3 else "1"))
            d.add(f'$swrite({at}, "%s", "%d"); k = 0;')
            got = characters(stored("%d", count))
            if got == "%d":
                d.add(f'n = $sscanf("19", {at}, k); $display("format %0d %0d", n, k);')
                d.expected.append("format 1 19")
            d.add(f'n = $sscanf("word 5", "%s %d", {at}, k); $display("target %0d %0d", n, k);')
            d.expected.append("target 2 5")
            show("scanned text", "word")
            d.add(f'$swrite({at}, "keep"); n = $sscanf("", "%s", {at}); '
                  '$display("end %0d", n);')
            d.expected.append("end -1")
            show("not assigned", "keep")
            yield d


LITERALS = {"empty": "", "one": "Q", "short": "abc", "equal": "abcde", "long": "abcdefg"}


def literal_files():
    for array in ARRAYS:
        for place in TEXT_PLACES:
            if place == "row" and ARRAYS[array][1] is None:
                continue
            d, count, at = text_design(
                f"literal_{array}_{place}", "string literals that are assigned and cast to an "
                "array of bytes", "5.9", array, place)
            if count is None:
                texts = {k: v for k, v in LITERALS.items() if v}
            else:
                texts = LITERALS
            for label, text in texts.items():
                want = hexes(stored(text, count))
                d.add(f'{at} = "{text}"; r = {at}; show("{label}");')
                d.expected.append(f"{label} {want}")
                d.add(f'{at} = T\'("{text}"); r = {at}; show("{label} cast");')
                d.expected.append(f"{label} cast {want}")
            yield d
        d, count, _ = text_design(f"literal_{array}_contexts", "string literals for an array of "
                                  "bytes in declarations, arguments and results", "5.9", array,
                                  "variable")
        want = {label: hexes(stored(text, count)) for label, text in LITERALS.items()}
        d.package += ['class box; T v = "abc"; endclass',
                      'function automatic T made(); return "abcdefg"; endfunction',
                      "function automatic void take(input T q); r = q; endfunction"]
        d.items += ['T w = "abc";', "box o = new;",
                    'task automatic own(); T q = "abcdefg"; r = q; endtask']
        for label, code, key in (("declared", "r = w;", "short"),
                                 ("property", "r = o.v;", "short"),
                                 ("automatic", "own();", "long"),
                                 ("argument", 'take("abc");', "short"),
                                 ("result", "r = made();", "long"),
                                 ("scheduled", 'g <= "abcde"; #1 r = g;', "equal")):
            d.add(f'{code} show("{label}");')
            d.expected.append(f"{label} {want[key]}")
        if count is not None:
            d.items.insert(0, 'localparam T P = "abcdefg";')
            d.add('r = P; show("parameter");')
            d.expected.append(f"parameter {want['long']}")
        yield d


# --- How often the operands are evaluated -------------------------------------------------

# --- What changes an array where it is held ------------------------------------------------

def held_array(d, t, place):
    """Declares the array of type t at the place; gives the place's expression."""
    _, first, items, before, at = PLACES[place]
    if place.startswith("interface"):
        d.before = ["interface bus;", "  import p::*;", *(f"  {m}" for m in first), "endinterface"]
    else:
        d.package += first
    d.items = list(items)
    d.add(*before)
    return at


def in_method(d):
    """Moves the statements into a method of the class that has the property."""
    d.items = ["class box;", "  T v;", "  task run();", *(f"    {line}" for line in d.lines),
               "  endtask", "endclass", "box o = new;"]
    d.lines = ["o.run();"]


ORDERED = {  # the type, its value, and the with clause with the key it gives
    "ints": (Fixed(INT, 0, 4), [3, -1, 4, 1, 5], "", lambda v: int(v, 2) ^ 1 << 31),
    "down": (Fixed(INT, 3, 0), [2, 7, -7, 1], "", lambda v: int(v, 2) ^ 1 << 31),
    "strings": (Fixed(Str(), -1, 1), ["pear", "", "fig"], "", lambda v: v),
    "reals": (Fixed(Real(), 1, 3), [2.5, -1.25, 0.5], "", lambda v: v),
    "records": (Fixed(REC, 0, 2), [[3, "c", 1], [1, "a", 3], [2, "b", 2]],
                " with (item.s)", lambda v: v[1]),
    "lists": (Fixed(Sized(INT), 0, 2), [[1, 2], [], [3, 4, 5]], " with (item.size())", len),
    "two": (Fixed(Fixed(INT, 0, 1), 0, 2), [[2, 5], [9, 1], [4, 3]], " with (item[1])",
            lambda v: int(v[1], 2)),
}


def order_files():
    for name, (t, raw, clause, key) in ORDERED.items():
        for place in PLACES:
            if place in ("queue_element", "map_element"):
                continue  # A fixed-size array there has no methods yet.
            v = t.value(raw)
            d = Design(f"order_{name}_{place}", f"ordering {PLACES[place][0]} that is an array",
                       "7.12.2" + (" 25.9" if "interface" in place else "")
                       + (" 8.4" if place in HELD_BY_OBJECT else ""))
            d.package = [*declarations(t), "T a, r;", *show_task(t)]
            at = held_array(d, t, place)
            d.add(*t.fill("a", v))
            for method, result in (("sort", sorted(v, key=key)),
                                   ("rsort", sorted(v, key=key, reverse=True)),
                                   ("reverse", v[::-1])):
                d.add(f"{at} = a; {at}.{method}(){clause if method != 'reverse' else ''}; "
                      f"r = {at};")
                d.show(method, t, result)
            d.add(f"{at}.shuffle(); {at}.sort(){clause}; r = {at};")
            d.show("shuffle", t, sorted(v, key=key))
            d.add("r = a;")
            d.show("original", t, v)
            if place == "this":
                in_method(d)
            yield d


MEMORIES = {  # the type of an element, and the words of the file, the same in both radixes
    "logic": (Int(8), ["11", "x0", "01", "1z"]),
    "bit": (Int(16, False), ["10", "01", "11", "00"]),
    "int": (INT, ["1", "0", "10", "11"]),
}


def memory_files():
    for name, (element, words) in MEMORIES.items():
        for array, (left, right) in (("up", (0, 3)), ("down", (5, 2))):
            t = Fixed(element, left, right)
            low = min(left, right)
            for place in PLACES:
                if place in ("queue_element", "map_element", "property_element",
                             "interface_element", "array_element"):
                    continue  # These tasks take a whole variable or member only, so far.
                d = Design(f"memory_{name}_{array}_{place}",
                           f"the tasks that load and save a memory on {PLACES[place][0]}",
                           "21.3.4.4 21.4 21.5" + (" 25.9" if "interface" in place else "")
                           + (" 8.4" if place in HELD_BY_OBJECT else ""))
                d.package = [*declarations(t), "T a, r;", "int fd, n;", *show_task(t)]
                at = held_array(d, t, place)
                if "." in at:
                    d.package += [f"function automatic int put(output {element.spell('x')}, "
                                  "input int n);", "  x = 1; return n;", "endfunction"]

                def shown(label, cells):
                    """cells: the values by address, from the lowest one."""
                    d.show(label, t, cells if left <= right else cells[::-1])

                for radix, digit in (("b", 1), ("h", 4)):
                    read = ["".join(c * digit if c in "xz" else format(int(c), f"0{digit}b")
                                    for c in word).rjust(element.width, "0") for word in words]
                    d.add('fd = $fopen("in.mem", "w"); $fdisplay(fd, "'
                          + " ".join(words) + '"); $fclose(fd);',
                          f'$readmem{radix}("in.mem", {at}); r = {at};')
                    shown(f"read {radix}", read)
                    d.add(f'$writemem{radix}("out.mem", {at}); a = {at}; '
                          f'$readmem{radix}("out.mem", r);')
                    shown(f"written {radix}", read)
                    # Two words, to the upper addresses, and to them in reverse.
                    d.add(f'fd = $fopen("two.mem", "w"); $fdisplay(fd, "{words[2]} {words[0]}"); '
                          "$fclose(fd);",
                          f'$readmem{radix}("two.mem", {at}, {low + 1}, {low + 2}); r = {at};')
                    shown(f"part {radix}", [read[0], read[2], read[0], read[3]])
                    d.add(f'$readmem{radix}("two.mem", {at}, {low + 3}, {low + 2}); r = {at};')
                    shown(f"down {radix}", [read[0], read[2], read[0], read[2]])
                    if "." not in at:
                        continue  # slang warns of the next call there.
                    # An address that changes the array, which keeps the change.
                    d.add(f'$readmem{radix}("two.mem", {at}, put({at}[{low}], {low + 1}), '
                          f"{low + 2}); r = {at};")
                    shown(f"changed {radix}", [element.value(1), read[2], read[0], read[2]])
                size = element.width // 8
                data = [65 + i for i in range(4 * size)]
                cells = ["".join(f"{b:08b}" for b in data[i:i + size])
                         for i in range(0, len(data), size)]
                d.add('fd = $fopen("in.bin", "wb"); $fwrite(fd, "%s", "'
                      + "".join(map(chr, data)) + '"); $fclose(fd);',
                      f'fd = $fopen("in.bin", "rb"); n = $fread({at}, fd); $fclose(fd); r = {at};',
                      '$write("%0d ", n);')
                d.show("bytes", t, cells if left <= right else cells[::-1])
                d.expected[-1] = f"{len(data)} " + d.expected[-1]
                d.add(f'fd = $fopen("in.bin", "rb"); n = $fread({at}, fd, {low + 2}, 1); '
                      f"$fclose(fd); r = {at};", '$write("%0d ", n);')
                cells = [cells[0], cells[1], cells[0], cells[3]]
                d.show("one word", t, cells if left <= right else cells[::-1])
                d.expected[-1] = f"{size} " + d.expected[-1]
                if place == "this":
                    in_method(d)
                yield d


def memory_enum_files():
    for place in ("variable", "property", "member", "interface"):
        d = Design(f"memory_enum_{place}", "$readmem stops at a word that is no value of the "
                   f"enumerated type of {PLACES[place][0]}", "21.4.2")
        d.package = ["typedef enum logic [1:0] {A = 1, B, C} T0;", "typedef T0 T[0:1];", "int fd;"]
        at = held_array(d, None, place)
        d.add('fd = $fopen("in.mem", "w"); $fdisplay(fd, "2 1"); $fclose(fd);',
              f'$readmemh("in.mem", {at});', f'$display("%s %s", {at}[0].name, {at}[1].name);',
              'fd = $fopen("in.mem", "w"); $fdisplay(fd, "3 0"); $fclose(fd);',
              f'«»$readmemh("in.mem", {at});', '$display("not reached");')
        d.expected = ["B A"]
        d.error = '$readmemh: "in.mem" line 1: 0 is no value of the enumerated type [top @ 0ns]'
        yield d


WAKES = {  # the statement, and the bytes of the array after it, from v[0]
    "whole": ("{v} = '{4, 3, 2, 1};", (4, 3, 2, 1)),
    "sort": ("{v}.sort();", (1, 2, 3, 4)),
    "reverse": ("{v}.reverse();", (4, 3, 2, 1)),
    "readmemh": ('$readmemh("w.mem", {v});', (10, 11, 12, 13)),
    "fread": ('n = $fread({v}, fd);', (81, 82, 83, 84)),
    "text": ('$swrite({v}, "%s", "abcd");', (97, 98, 99, 100)),
    "argument": ("give({v});", (5, 6, 7, 8)),
    "part": ("{v}[0] = 9;", (9, 6, 7, 8)),
}


def wake_files():
    for place, members, path in (("interface", "byte v[4];", "v"),
                                 ("interface_member", "struct { int h; byte v[4]; } f;", "f.v")):
        for held, handle in (("variable", "o"), ("property", "b.h")):
            d = Design(f"wake_{place}_{held}", f"what reads {PLACES[place][0]} follows each "
                       f"change through a handle held by a {held}",
                       "25.9 9.2.2.2 9.4.2 10.3.2")
            d.package = ["function automatic void give(output byte q[4]); q = '{5, 6, 7, 8}; "
                         "endfunction"]
            d.before = ["interface bus;", f"  {members}", "  byte first, second;", "  int seen;",
                        f"  assign first = {path}[0];", f"  always_comb second = {path}[1];",
                        f"  always @({path}[2]) seen++;", "endinterface"]
            d.items = ["bus u();", "virtual bus o = u;", "class box; virtual bus h; endclass",
                       "box b = new;", "int fd, n;", "byte last;", f"assign last = u.{path}[3];",
                       'task line(string what); #1 $display("%s %0d %0d %0d %0d", what, u.first, '
                       "u.second, last, u.seen); endtask"]
            d.add('b.h = u; fd = $fopen("w.mem", "w"); $fdisplay(fd, "a b c d"); $fclose(fd);',
                  'fd = $fopen("w.bin", "wb"); $fwrite(fd, "QRST"); $fclose(fd);',
                  'fd = $fopen("w.bin", "rb"); #1;')
            third, seen = 0, 0
            for label, (statement, after) in WAKES.items():
                seen, third = seen + (after[2] != third), after[2]
                d.add(statement.replace("{v}", f"{handle}.{path}") + f' line("{label}");')
                d.expected.append(f"{label} {after[0]} {after[1]} {after[3]} {seen}")
            yield d


def once_files():
    item = "typedef struct { int n; string s; } item_t;"
    package = ["typedef byte row_t[2];", "typedef struct { int n; byte d[2]; } rec_t;", item]
    members = "row_t v; rec_t r; row_t a[2]; item_t q[$]; row_t d[];"
    helpers_ = ["int calls;",
                "function automatic int ix(); calls++; return 1; endfunction",
                "function automatic row_t row(byte b); calls++; return '{b, 7}; endfunction",
                "function automatic void take(input row_t z); $write(\" %0d %0d\", z[0], z[1]); "
                "endfunction",
                "function automatic void give(output row_t z); z = '{8, 9}; endfunction",
                "function automatic void swap(inout row_t z); z = '{z[1], z[0]}; endfunction",
                "task line(string what); $display(\" %s %0d\", what, calls); calls = 0; endtask"]
    forms = [  # what it does, its name, the values it prints, the calls
        ("{H}.v = x;", "target", "", 1),
        ("y = {H}.v; take(y);", "source", " 1 2", 1),
        ("$write(\" %b\", {H}.v == x);", "compared", " 1", 1),
        ("{H}.r = r;", "structure", "", 1),
        ("{H}.r.d = x;", "member", "", 1),
        ("$write(\" %b\", {H}.r == r);", "compared structure", " 0", 1),
        ("{H}.a[ix()] = x;", "element", "", 2),
        ("y = {H}.a[ix()]; take(y);", "element read", " 1 2", 2),
        ("$write(\" %b\", {H}.a[ix()] != x);", "element compared", " 0", 2),
        ("take({H}.a[ix()]);", "input", " 1 2", 2),
        ("give({H}.a[ix()]);", "output", "", 2),
        # At the call and on return (SIR_SPEC.md 8).
        ("swap({H}.a[ix()]);", "inout", "", 4),
        ("take({H}.a[ix()]);", "input after", " 9 8", 2),
        ("{H}.q = q;", "queue", "", 1),
        ("{H}.q.push_back(q[ix()]);", "push", "", 2),
        ("$write(\" %0d\", {H}.q.size());", "size", " 3", 1),
        ("$write(\" %b\", {H}.q == q);", "queue compared", " 0", 1),
        ("c = 1; q = c ? {H}.q : q; $write(\" %0d\", q.size());", "condition", " 3", 1),
        ("c = 0; q = c ? {H}.q : q; $write(\" %0d\", q.size());", "condition not taken", " 3", 0),
        ("c = 1'bx; q = c ? {H}.q : q; $write(\" %0d\", q.size());", "condition unknown", " 3", 1),
        ("{H}.d = new[2]; {H}.d[ix()] = row(3);", "row", "", 4),
        ("y = {H}.d[ix()]; take(y);", "row read", " 3 7", 2),
        ("$write(\" %b\", {H}.d[ix()] == row(3));", "row compared", " 1", 3),
        ("give({H}.d[ix()]);", "row output", "", 2),
        ("$write(\"%s\", $sformatf(\" %0d\", {H}.d[ix()][1]));", "row element", " 9", 2),
        ("$write(\" %0d\", $size($sformatf(\"%p\", {H}.a[ix()])) != 0);", "printed", " 1", 2),
        ("x = row(5) == row(5) ? row(1) : row(2); take(x);", "calls", " 1 7", 3),
        ("{H}.v = x; {H}.v.reverse();", "order", "", 2),
        ("y = {H}.v; take(y);", "order read", " 7 1", 1),
        ("{H}.a[ix()].sort();", "element order", "", 2),
        ("take({H}.a[ix()]);", "element order read", " 8 9", 2),
        ("$writememh(\"once.mem\", {H}.v);", "memory written", "", 1),
        ("$readmemh(\"once.mem\", {H}.r.d);", "memory read", "", 1),
        ("y = {H}.r.d; take(y);", "memory", " 7 1", 1),
    ]
    for place, title, before, items, start, handle in (
            ("object", "an object", [], ["box o[2];",
             "function automatic box held(); calls++; return o[0]; endfunction"],
             ["o[0] = new; o[1] = new;"], "held()"),
            ("interface", "a virtual interface",
             ["interface bus;", "  import p::*;", f"  {members}", "endinterface"],
             ["bus u();", "bus w();", "virtual bus o[2];",
              "function automatic virtual bus held(); calls++; return o[0]; endfunction"],
             ["o[0] = u; o[1] = w;"], "held()"),
            ("elements", "an element of an array of objects", [], ["box o[2];"],
             ["o[0] = new; o[1] = new;"], "o[ix()]")):
        d = Design(f"once_{place}", f"each operand is evaluated once, in {title}",
                   "7.4.6 7.6 11.4.11 13.5")
        d.package = [*package, f"class box; {members} endclass", *helpers_]
        d.before = before
        d.items = [*items, "row_t x, y;", "rec_t r;", "item_t q[$];", "logic c;"]
        d.add(*start, "x = '{1, 2}; r = '{3, '{4, 5}};",
              'begin automatic item_t e = \'{1, "a"}; q.push_back(e); e = \'{2, "b"}; '
              "q.push_back(e); end")
        for code, label, text, count in forms:
            d.add(f'{code.replace("{H}", handle)} line("{label}");')
            d.expected.append(f"{text} {label} {count}")
        yield d
        # Whole arrays as arguments: an output is copied back through the
        # handle that is found on return, and an inout at the call too.
        e = Design(f"once_argument_{place}", f"the handle of a whole array that is an argument, in "
                   f"{title}", "13.5.1 13.5.2 7.7")
        e.package, e.before, e.items = d.package, d.before, [
            *items, "row_t y;",
            "task automatic later(output row_t z); #1 z = '{5, 6}; endtask"]
        e.add(*start)
        for code, label, text, count in (
                ("give({H}.v);", "output", "", 1), ("take({H}.v);", "input", " 8 9", 1),
                ("swap({H}.v);", "inout", "", 2), ("take({H}.v);", "input after", " 9 8", 1),
                ("give({H}.r.d);", "member output", "", 1),
                ("take({H}.r.d);", "member input", " 8 9", 1),
                ("later({H}.v);", "task output", "", 1),
                ("take({H}.v);", "after the task", " 5 6", 1)):
            e.add(f'{code.replace("{H}", handle)} line("{label}");')
            e.expected.append(f"{text} {label} {count}")
        yield e


def quiet_files():
    """What the comparisons report while they run."""
    d = Design("compare_other_keys", "associative arrays with other keys are compared without a "
               "read of an entry that is not there", "7.4.6 7.8.6 11.4.5")
    d.items = ["int m[string], n[string];", "int q[int][$], r[int][$];",
               "typedef struct { int a; string b; } rec_t;", "rec_t s[int], t[int];"]
    d.add('m["a"] = 1; n["b"] = 1; q[1] = \'{1}; r[2] = \'{1};',
          's[1] = \'{1, "x"}; t[2] = \'{1, "x"};')
    d.say("integers", "%0d %0d", "m == n, m != n", "0 1")
    d.say("queues", "%0d %0d", "q == r, q != r", "0 1")
    d.say("structures", "%0d %0d", "s == t, s != t", "0 1")
    d.warnings = []
    yield d
    d = Design("compare_bound_warning", "a typed pattern that drops elements beyond the bound of "
               "its queues is reported at the assignment, and as an operand at itself", "10.9 7.10.5 11.4.5")
    d.package = ["typedef int short_t[$:1];", "typedef short_t pair_t[2];"]
    d.items = ["int q[$] = '{1, 2, 3};", "int one[$] = '{1};", "pair_t v;"]
    d.add("«»v = pair_t'{one, q};")
    d.say("assigned", "%0d %0d", "v[0].size(), v[1].size()", "1 2")
    d.say("compared", "%0d", "v == «»pair_t'{one, q}", "1")
    d.say("compared on the left", "%0d", "«»pair_t'{one, q} == v", "1")
    d.warnings = ["queue operation exceeds its declared bound"] * 3
    yield d


def instance_files():
    for name in ("bytes", "record", "records", "queue", "dynamic", "record_queue", "map"):
        t, a, b, _ = values(name)
        d = Design(f"instance_{name}", f"a virtual interface handle that names one instance and "
                   f"another, with members of type {name}", "25.9")
        d.package = [*declarations(t), "T a, b, r;", *show_task(t)]
        d.before = ["interface bus;", "  import p::*;", "  T v;", "  modport view(input v);",
                    "endinterface"]
        d.items = ["bus u();", "bus w();", "virtual bus h;", "virtual bus.view only;",
                   "virtual bus both[2];"]
        d.add(*t.fill("a", a), *t.fill("b", b), "h = u; h.v = a; h = w; h.v = b; r = u.v;")
        d.show("one", t, a)
        d.add("r = w.v;")
        d.show("other", t, b)
        d.add("w.v = u.v; r = h.v;")
        d.show("through the handle", t, a)
        d.add("both[0] = u; both[1] = w; u.v = b;")
        d.say("equal", "%b%b", "both[0].v == both[1].v, u.v == both[0].v",
              t.equal(b, a) + t.equal(b, b))
        d.add("both[1].v = both[0].v; r = w.v;")
        d.show("copied", t, b)
        d.add("only = u; u.v = a; r = only.v;")
        d.show("modport", t, a)
        yield d


# --- What the standard does not allow -----------------------------------------------------

ILLEGAL = [
    ("compare_sizes", "arrays of different sizes are not of equivalent types (6.22.2)",
     "7.4.6 6.22.2", ["byte f[2], g[3];", "bit y;"], "y = f «»== g;",
     "invalid operands to binary expression ('byte$[2]' and 'byte$[3]')"),
    ("compare_elements", "arrays with different element types are not equivalent (6.22.2)",
     "7.4.6 6.22.2", ["int f[2];", "byte g[2];", "bit y;"], "y = f «»== g;",
     "invalid operands to binary expression ('int$[2]' and 'byte$[2]')"),
    ("assign_elements", "arrays with different element types are not assignment compatible "
     "(7.6)", "7.6", ["class box; int v[2]; endclass", "box o = new;", "byte g[2];"],
     "o.v «»= g;", "value of type 'byte$[2]' cannot be assigned to type 'int$[2]'"),
    ("less_than", "whole arrays have no order (11.2.2)", "11.2.2",
     ["byte f[2], g[2];", "bit y;"], "y = f «»< g;",
     "invalid operands to binary expression ('byte$[2]' and 'byte$[2]')"),
    ("add", "whole arrays have no arithmetic (11.2.2)", "11.2.2",
     ["byte f[2], g[2];"], "f = f «»+ g;",
     "invalid operands to binary expression ('byte$[2]' and 'byte$[2]')"),
    ("wildcard", "nor the wildcard equality (11.4.6)", "11.4.6",
     ["logic [3:0] f[2], g[2];", "bit y;"], "y = f «»==? g;",
     "invalid operands to binary expression ('logic[3:0]$[2]' and 'logic[3:0]$[2]')"),
]


def generated():
    yield from place_files()
    yield from compare_files()
    yield from initial_files()
    yield from parameter_files()
    yield from rows_files()
    yield from text_files()
    yield from literal_files()
    yield from order_files()
    yield from memory_files()
    yield from memory_enum_files()
    yield from wake_files()
    yield from once_files()
    yield from quiet_files()
    yield from instance_files()


def header(name, title, clauses, extra, four=False, kind="simulation"):
    return ["/*", f":name: {PREFIX}{name}", f":description: {title}", ":tags: values containers",
            f":type: {kind}", f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai",
            f":fourstate: {'yes' if four else 'no'}", ":nondeterministic: no",
            f":generator: gen_whole_value_matrix.py@{VERSION}", ":top_module: top", *extra,
            "*/", "// Generated by tools/gen_whole_value_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for d in generated():
        name = PREFIX + d.name
        assert f"{name}.sv" not in out, name
        body = d.body()
        four = any("'bx" in line or "'bz" in line or "x" * 4 in line for line in body)
        extra = [f":expected_stdout: @{name}.expected"]
        if d.error is not None:
            extra += [":expected_exit: 2", f":expected_stderr: @{name}.stderr"]
        if d.warnings is not None:
            extra.append(f":expected_stderr: @{name}.stderr")
        text = header(d.name, d.title, d.clauses, extra, four) + body
        if d.warnings is not None:
            places = [(n, line.index("«»") + 1)
                      for n, line in enumerate(text, 1) if "«»" in line]
            out[f"{name}.stderr"] = "".join(
                f"{name}.sv:{n}:{column}: warning: {warning}\n"
                for (n, column), warning in zip(places, d.warnings, strict=True))
            text = [line.replace("«»", "") for line in text]
        if d.error is not None:
            line = next(n for n, line in enumerate(text, 1) if "«»" in line)
            text[line - 1] = text[line - 1].replace("«»", "")
            out[f"{name}.stderr"] = f"{name}.sv:{line}: error: {d.error}\n"
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(d.expected) + "\n"
    for name, why, clauses, decls, statement, error in ILLEGAL:
        body = ["module top;", *(f"  {d}" for d in decls), f"  initial {statement}", "endmodule"]
        extra = [f":should_fail_because: {why}", ":expected_error: @"]
        text = header(f"illegal_{name}", f"illegal: {why}", clauses, extra, False,
                      "elaboration") + body
        line = next(n for n, t in enumerate(text, 1) if "«»" in t)
        column = text[line - 1].index("«»") + 1
        text[line - 1] = text[line - 1].replace("«»", "")
        text[text.index(":expected_error: @")] = f":expected_error: {line}:{column}: error: {error}"
        out[f"{PREFIX}illegal_{name}.sv"] = "\n".join(text) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")} if SUITE.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = SUITE / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(SUITE / name)
        if not args.check:
            (SUITE / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
