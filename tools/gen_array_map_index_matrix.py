#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the array methods with index and map, also on
associative arrays (7.12, 7.12.1 to 7.12.5; VALUE_SEMANTICS.md 7.9;
TEST_SUITE.md, "P17 M1 matrix").

  tools/gen_array_map_index_matrix.py           # writes the files
  tools/gen_array_map_index_matrix.py --check   # exit 1 if a file differs

The rules, which a small model computes here:
- a method visits a fixed array from its left bound to its right one, a
  dynamic array or queue from index 0 upward and an associative array in
  the order of its keys; find_last and find_last_index go the other way;
- a method that returns a value uses the array as it was at the start of
  the call, whatever its with clause writes, and evaluates the clause once
  for each element that it visits;
- item.index is the declared index, the position from 0, or the key;
- map gives an array with the range, size or keys of its source;
- the type that unique compares has the relational operators.

The parts, each covering pairs of axes:
- <array>_<methods>: the array (its range or key type; also empty) x the
  methods, with the number of evaluations of the clause;
- <array>_index: the same arrays x the methods with clauses of item.index;
- <array>_map: the same arrays x map;
- element: the element type x the array x the methods;
- place: where the call is and where the arrays are;
- use: what takes the result of map;
- write: what the with clause writes x the array x the methods;
- record: arrays of unpacked structures x the methods x the target;
- illegal: the neighbours that 7.12 does not allow.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "array_walk_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

REDUCTIONS = ("sum", "product", "and", "or", "xor")
FINDS = ("find", "find_index", "find_first", "find_first_index", "find_last", "find_last_index")


# --- The model ----------------------------------------------------------------

def signed(value, bits=32):
    value &= (1 << bits) - 1
    return value - (1 << bits) if value >> (bits - 1) else value


def reduce(name, values):
    """7.12.3 on int values; an empty array gives the identity."""
    result = {"product": 1, "and": -1}.get(name, 0)
    for v in values:
        result = {"sum": result + v, "product": result * v, "and": result & v,
                  "or": result | v, "xor": result ^ v}[name]
    return signed(result)


def extreme(name, keys):
    """The position of the first least or greatest key."""
    best = None
    for p, key in enumerate(keys):
        if best is None or (key < keys[best] if name == "min" else key > keys[best]):
            best = p
    return [] if best is None else [best]


def found(name, truth):
    """The positions that a find method takes, and how many it visits."""
    order = range(len(truth))
    if name.startswith("find_last"):
        order = reversed(order)
    taken, visits = [], 0
    for p in order:
        visits += 1
        if truth[p]:
            taken.append(p)
            if name not in ("find", "find_index"):
                break
    return taken, visits


def distinct(keys):
    seen, taken = [], []
    for p, key in enumerate(keys):
        if key not in seen:
            seen.append(key)
            taken.append(p)
    return taken


# --- The arrays of the walk part ------------------------------------------------

VALUES = (6, 9, 2, 5, 13)


class Array:
    """An array of int: its dimension, its indices in the order of the walk,
    and how an index is written, printed and made a number."""

    def __init__(self, name, dim, keys, *, fixed=False, key="int", number="int'({})",
                 value=lambda k: k, show=("%0d", "{}"), shown=str, literal=str, decls=(),
                 setup=(), index=True):
        self.name, self.dim, self.keys, self.fixed = name, dim, keys, fixed
        self.key, self.number, self.value = key, number, value
        self.show, self.shown, self.literal = show, shown, literal
        self.decls, self.setup, self.index = list(decls), list(setup), index
        self.assoc = not fixed and dim not in ("[]", "[$]", "[$:6]")

    def fill(self, target):
        if not self.assoc:
            return [f"{target} = '{{{', '.join(map(str, VALUES))}}};"]
        # Not in the order of the keys.
        order = [3, 0, 4, 2, 1]
        return [f"{target}[{self.literal(self.keys[p])}] = {VALUES[p]};" for p in order]


def quoted(text):
    return f'"{text}"'


def arrays():
    far = [1, 5, 2 ** 64, 2 ** 70 + 3, 2 ** 79]
    enum = [("GREEN", 1), ("RED", 4), ("BLUE", 6), ("WHITE", 7), ("BLACK", 9)]
    return [
        Array("fixed_up", "[0:4]", [0, 1, 2, 3, 4], fixed=True),
        Array("fixed_down", "[4:0]", [4, 3, 2, 1, 0], fixed=True),
        Array("fixed_negative", "[-2:2]", [-2, -1, 0, 1, 2], fixed=True),
        Array("fixed_offset_down", "[7:3]", [7, 6, 5, 4, 3], fixed=True),
        Array("dynamic", "[]", [0, 1, 2, 3, 4]),
        Array("queue", "[$]", [0, 1, 2, 3, 4]),
        Array("bounded_queue", "[$:6]", [0, 1, 2, 3, 4]),
        Array("key_int", "[int]", [-30, -1, 0, 4, 100]),
        Array("key_byte_unsigned", "[byte unsigned]", [1, 5, 100, 200, 255], key="byte unsigned"),
        Array("key_logic_signed", "[logic signed [4:0]]", [-16, -2, 0, 7, 15],
              key="logic signed [4:0]"),
        Array("key_wide", "[bit [79:0]]", far, key="bit [79:0]", number="int'({} % 97)",
              value=lambda k: k % 97, show=("%h", "{}"), shown=lambda k: f"{k:020x}",
              literal=lambda k: f"80'h{k:x}"),
        Array("key_string", "[string]", ["", "B", "a", "aa", "b"], key="string",
              number="{}.len()", value=len, show=("<%s>", "{}"), shown=lambda k: f"<{k}>",
              literal=quoted),
        Array("key_enum", "[color_t]", enum, key="color_t", value=lambda k: k[1],
              show=("%s", "{}.name()"), shown=lambda k: k[0], literal=lambda k: k[0],
              decls=["typedef enum int {RED = 4, GREEN = 1, WHITE = 7, BLUE = 6, BLACK = 9} "
                     "color_t;"]),
        Array("key_class", "[key_c]", [10, 7, 30, 2, 8], key="key_c", number="{}.id",
              show=("%0d", "{}.id"), literal=lambda k: f"k{k}",
              decls=["class key_c;", "  int id;", "  function new(int i); id = i; endfunction",
                     "endclass", "key_c k10, k7, k30, k2, k8;"],
              # The order of the keys is that in which the objects were made
              # (UNSPECIFIED_BEHAVIOR.md J8).
              setup=[f"k{k} = new({k});" for k in (10, 7, 30, 2, 8)]),
        Array("key_struct", "[key_t]", [(1, "a"), (1, "b"), (2, ""), (2, "z"), (3, "a")],
              key="key_t", index=False, show=("%0d%s", "{0}.n, {0}.s"),
              shown=lambda k: f"{k[0]}{k[1]}", literal=lambda k: f"key_t'{{{k[0]}, \"{k[1]}\"}}",
              decls=["typedef struct { byte n; string s; } key_t;"]),
    ]


class Lines:
    """The statements of one design and what they print."""

    def __init__(self):
        self.code, self.expected = [], []

    def add(self, *code):
        self.code += code

    def value(self, label, expression, value, show="%0d"):
        self.add(f'$display("{label}: {show}", {expression});')
        self.expected.append(f"{label}: {value}")

    def each(self, label, name, show, items):
        """An array: its elements in the order of foreach, with indices if
        show has two formats."""
        self.add(f'$write("{label}:");', f"foreach ({name}[i]) $write({show});",
                 '$display("");')
        self.expected.append(f"{label}:" + "".join(f" {i}" for i in items))


def clauses(array, names):
    """Clauses of int type: the text with the iterator and the value for an
    element and its index."""
    out = {"item": ("item % 4", lambda v, k: v % 4)}
    if array.index:
        out["index"] = (array.number.format("item.index()"), lambda v, k: array.value(k))
        out["both"] = ("int'(item * " + array.number.format("item.index(1)") + " % 7)",
                       lambda v, k: signed(abs(v * array.value(k)) % 7 *
                                           (-1 if v * array.value(k) < 0 else 1)))
    return {n: c for n, c in out.items() if n in names}


def contents(array, empty):
    """The elements and indices in the order of the walk."""
    return [] if empty else list(zip(VALUES, array.keys))


def walk_reductions(array, lines, entries, tag, names):
    for name in REDUCTIONS:
        if "item" in names:
            lines.value(f"{tag}{name}", f"a.{name}()", reduce(name, [v for v, _ in entries]))
        for label, (text, value) in clauses(array, names).items():
            lines.value(f"{tag}{name} {label}", f"a.{name} with ({text})",
                        reduce(name, [value(v, k) for v, k in entries]))
    if "item" in names:
        lines.add("calls = 0;", "n = a.sum with (tick(item + 1));")
        lines.value(f"{tag}sum evaluations", "n, calls",
                    f"{reduce('sum', [v + 1 for v, _ in entries])} {len(entries)}", "%0d %0d")


def walk_extremes(array, lines, entries, tag, names):
    show = '" %0d", r[i]'
    for name in ("min", "max"):
        if "item" in names:
            lines.add(f"r = a.{name};")
            keys = [v for v, _ in entries]
            lines.each(f"{tag}{name}", "r", show, [entries[p][0] for p in extreme(name, keys)])
        for label, (text, value) in clauses(array, names).items():
            lines.add(f"r = a.{name} with ({text});")
            keys = [value(v, k) for v, k in entries]
            lines.each(f"{tag}{name} {label}", "r", show,
                       [entries[p][0] for p in extreme(name, keys)])
        if "item" in names:
            lines.add("calls = 0;", f"r = a.{name} with (tick(item));")
            lines.value(f"{tag}{name} evaluations", "r.size(), calls",
                        f"{min(len(entries), 1)} {len(entries)}", "%0d %0d")


def walk_locators(array, lines, entries, tag, names):
    def result(label, name, taken):
        if name.endswith("_index"):
            spec, text = array.show
            lines.each(label, "x", f'" {spec}", {text.format("x[i]")}',
                       [array.shown(entries[p][1]) for p in taken])
        else:
            lines.each(label, "r", '" %0d", r[i]', [entries[p][0] for p in taken])

    for name in (*FINDS, "unique", "unique_index"):
        if name.endswith("_index") and not array.index:
            continue  # Not supported yet for structure keys.
        target = "x" if name.endswith("_index") else "r"
        if name.startswith("unique"):
            if "item" in names:
                lines.add(f"{target} = a.{name};")
                result(f"{tag}{name}", name, distinct([v for v, _ in entries]))
            for kind, (text, value) in clauses(array, names).items():
                lines.add(f"{target} = a.{name} with ({text});")
                result(f"{tag}{name} {kind}", name, distinct([value(v, k) for v, k in entries]))
            continue
        for kind, (text, value) in clauses(array, names).items():
            lines.add(f"{target} = a.{name} with (({text}) > 1);")
            result(f"{tag}{name} {kind}", name,
                   found(name, [value(v, k) > 1 for v, k in entries])[0])
        if "item" in names:
            lines.add(f"{target} = a.{name} with (item > 100);")
            result(f"{tag}{name} none", name, [])
            lines.add("calls = 0;", f"{target} = a.{name} with (tick(item) == 2);")
            taken, visits = found(name, [v == 2 for v, _ in entries])
            lines.value(f"{tag}{name} evaluations", f"{target}.size(), calls",
                        f"{len(taken)} {visits}", "%0d %0d")


def walk_map(array, lines, entries, tag, names):
    spec, text = array.show
    show = f'" {spec}=%0d", {text.format("i")}, m[i]'

    def mapped(label, value):
        lines.each(f"{tag}{label}", "m", show,
                   [f"{array.shown(k)}={value(v, k)}" for v, k in entries])

    lines.add("m = a.map with (item + 1);")
    mapped("map", lambda v, k: v + 1)
    lines.add("m = a.map(x) with (-x);")
    mapped("map named", lambda v, k: -v)
    for kind, (clause, value) in clauses(array, names).items():
        lines.add(f"m = a.map with ({clause});")
        mapped(f"map {kind}", value)
    if array.index:
        # The clause's own type is that of the index.
        lines.add("ix = a.map with (item.index);")
        lines.each(f"{tag}map to index", "ix", f'" {spec}", {text.format("ix[i]")}',
                   [array.shown(k) for _, k in entries])
    lines.add("calls = 0;", "m = a.map with (tick(item * 3));")
    mapped("map counted", lambda v, k: v * 3)
    lines.value(f"{tag}map evaluations", "calls", len(entries))
    if entries:
        # The result is complete before the target, which is the source,
        # takes it.
        first = array.literal(array.keys[0])
        lines.add("m = a;", f"m = m.map with (item * 10 + m[{first}]);")
        mapped("map of itself", lambda v, k: v * 10 + VALUES[0])


def walk_order(array, lines, entries, tag, names):
    show = '" %0d", m[i]'
    for name in ("sort", "rsort"):
        for label, (text, value) in clauses(array, names).items():
            lines.add("m = a;", f"m.{name} with ({text});")
            # Equal keys keep their order.
            order = sorted(entries, key=lambda e: value(*e) if name == "sort" else -value(*e))
            lines.each(f"{tag}{name} {label}", "m", show, [v for v, _ in order])


WALKS = {"reductions": walk_reductions, "extremes": walk_extremes, "locators": walk_locators,
         "order": walk_order}


def walk_file(array, suffix, builds, names, title, clauses_):
    lines = Lines()
    if not array.fixed:
        for build in builds:
            build(array, lines, contents(array, True), "empty ", names)
    lines.add(*array.setup, *array.fill("a"))
    for build in builds:
        build(array, lines, contents(array, False), "", names)
    used = "\n".join(lines.code)
    decls = [*array.decls, f"int a{array.dim};"]
    if "m = " in used:
        decls.append(f"int m{array.dim};")
    if "ix = " in used:
        decls.append(f"{array.key} ix{array.dim};")
    decls += ["int r[$];", f"{array.key} x[$];", "int n, calls;"]
    code = ["module top;", *(f"  {d}" for d in decls), "  function int tick(int v);",
            "    calls++;", "    return v;", "  endfunction", "  initial begin",
            *(f"    {c}" for c in lines.code), "  end", "endmodule"]
    return (f"{array.name}_{suffix}", f"{title} over {array.name.replace('_', ' ')}", clauses_,
            code, lines.expected)


def walk_files():
    for array in arrays():
        walks = {f: b for f, b in WALKS.items() if f != "order" or not array.assoc}
        for family, build in walks.items():
            yield walk_file(array, family, [build], ("item",), family,
                            {"reductions": "7.12 7.12.3", "order": "7.12 7.12.2"}.get(
                                family, "7.12 7.12.1"))
        if array.index:
            yield walk_file(array, "index", list(walks.values()), ("index", "both"),
                            "methods with item.index", "7.12 7.12.1 7.12.2 7.12.3 7.12.4")
        yield walk_file(array, "map", [walk_map], ("index", "both"), "map", "7.12 7.12.4 7.12.5")


# --- Element types ----------------------------------------------------------------

class Element:
    """An element type: four values as written, how one is printed, and what
    it can do."""

    def __init__(self, name, type, values, show, shown, *, decls=(), setup=(), least=None,
                 greatest=None, unique, fourstate=False):
        self.name, self.type, self.values = name, type, values
        self.show, self.shown = show, shown
        self.decls, self.setup = decls, setup
        # The positions that min, max and unique take; None where a type has
        # no order.
        self.least, self.greatest, self.unique = least, greatest, unique
        self.fourstate = fourstate


ELEMENTS = [
    Element("bit", "bit", ["0", "1", "1", "0"], '"%b", {}', ["0", "1", "1", "0"],
            least=0, greatest=1, unique=[0, 1]),
    # An unknown comparison takes nothing; unique compares the bits.
    Element("logic", "logic [3:0]", ["4'b01x0", "4'b0011", "4'bz011", "4'b01x0"], '"%b", {}',
            ["01x0", "0011", "z011", "01x0"], least=0, greatest=0, unique=[0, 1, 2],
            fourstate=True),
    Element("wide", "logic signed [95:0]", ["-96'sd5", "96'sh1_0000_0000_0000_0000", "-96'sd5",
                                            "96'sd7"],
            '"%0d", {}', ["-5", "18446744073709551616", "-5", "7"], least=0, greatest=1,
            unique=[0, 1, 3]),
    Element("byte", "byte", ["-5", "100", "-128", "100"], '"%0d", {}', ["-5", "100", "-128", "100"],
            least=2, greatest=1, unique=[0, 1, 2]),
    Element("real", "real", ["1.5", "-2.25", "8.5", "-2.25"], '"%0.2f", {}',
            ["1.50", "-2.25", "8.50", "-2.25"], least=1, greatest=2, unique=[0, 1, 2]),
    Element("shortreal", "shortreal", ["0.5", "0.5", "-4.0", "3.25"], '"%0.2f", {}',
            ["0.50", "0.50", "-4.00", "3.25"], least=2, greatest=3, unique=[0, 2, 3]),
    Element("string", "string", ['"pq"', '"a"', '""', '"a"'], '"<%s>", {}',
            ["<pq>", "<a>", "<>", "<a>"], least=2, greatest=0, unique=[0, 1, 2]),
    Element("enum", "state_t", ["RUN", "IDLE", "RUN", "STOP"], '"%s", {}.name()',
            ["RUN", "IDLE", "RUN", "STOP"], least=1, greatest=3, unique=[0, 1, 3],
            decls=["typedef enum logic [1:0] {IDLE, RUN, STOP} state_t;"]),
    Element("packed_struct", "word_t", ["'{4'h9, 1'bx}", "'{4'h1, 1'b1}", "'{4'h9, 1'bx}",
                                        "'{4'h1, 1'b0}"],
            # Nothing compares with the x of the first.
            '"%b", {}', ["1001x", "00011", "1001x", "00010"], least=0, greatest=0,
            unique=[0, 1, 3], fourstate=True,
            decls=["typedef struct packed { logic [3:0] n; logic f; } word_t;"]),
    Element("class", "node_c", ["n0", "n1", "null", "n0"], '"%0d", id_of({})',
            ["10", "20", "-1", "10"], unique=[0, 1, 2],
            decls=["class node_c;", "  int id;", "  function new(int i); id = i; endfunction",
                   "endclass", "node_c n0 = new(10);", "node_c n1 = new(20);",
                   "function automatic int id_of(node_c c);",
                   "  return c == null ? -1 : c.id;", "endfunction"]),
]


def element_files():
    kinds = {"fixed": ("[2:5]", [2, 3, 4, 5]), "dynamic": ("[]", [0, 1, 2, 3]),
             "queue": ("[$]", [0, 1, 2, 3]), "assoc": ("[byte]", [-7, 0, 3, 90])}
    for e in ELEMENTS:
        lines = Lines()
        decls = list(e.decls)
        for kind, (dim, keys) in kinds.items():
            if kind == "assoc" and e.type in ("real", "shortreal"):
                continue  # Not supported yet as elements of associative arrays.
            a, m, b = f"a_{kind}", f"m_{kind}", f"b_{kind}"
            decls += [f"{e.type} {a}{dim}, {m}{dim};", f"bit {b}{dim};"]
            if kind == "assoc":
                lines.add(*(f"{a}[{keys[p]}] = {e.values[p]};" for p in (2, 1, 3, 0)))
            else:
                lines.add(f"{a} = '{{{', '.join(e.values)}}};")
            one = e.show.format
            show = e.show.format(f"{m}[i]").replace('"', '" ', 1)
            lines.add(f"{m} = {a}.map with (item);")
            lines.each(f"{kind} map", m, show, e.shown)
            lines.add(f"{m} = {a}.map with (item.index == {keys[1]} ? {a}[{keys[0]}] : item);")
            lines.each(f"{kind} map index", m, show,
                       [e.shown[0] if p == 1 else e.shown[p] for p in range(4)])
            same = "===" if e.fourstate else "=="
            lines.add(f"{b} = {a}.map with (bit'(item {same} {a}[{keys[0]}]));")
            lines.each(f"{kind} map to bit", b, f'" %b", {b}[i]',
                       [int(v == e.shown[0]) for v in e.shown])
            lines.add(f"r = {a}.find with (item.index != {keys[1]});")
            shown = one("r[i]").replace('"', '" ', 1)
            lines.each(f"{kind} find", "r", shown, [e.shown[p] for p in (0, 2, 3)])
            lines.add(f"r = {a}.find_last with (item {same} {a}[{keys[0]}]);")
            last = max(p for p in range(4) if e.shown[p] == e.shown[0])
            lines.each(f"{kind} find_last", "r", shown, [e.shown[last]])
            x = "y" if kind == "assoc" else "x"
            lines.add(f"{x} = {a}.find_index with (item {same} {a}[{keys[0]}]);")
            lines.each(f"{kind} find_index", x, f'" %0d", {x}[i]',
                       [keys[p] for p in range(4) if e.shown[p] == e.shown[0]])
            lines.add(f"r = {a}.unique;")
            lines.each(f"{kind} unique", "r", shown, [e.shown[p] for p in e.unique])
            lines.add(f"{x} = {a}.unique_index;")
            lines.each(f"{kind} unique_index", x, f'" %0d", {x}[i]', [keys[p] for p in e.unique])
            for name, at in (("min", e.least), ("max", e.greatest)):
                if at is not None:
                    lines.add(f"r = {a}.{name};")
                    lines.each(f"{kind} {name}", "r", shown, [e.shown[at]])
            lines.value(f"{kind} sum", f"{a}.sum with (int'(item {same} {a}[{keys[0]}]) * "
                                       f"(item.index + 1))",
                        sum(keys[p] + 1 for p in range(4) if e.shown[p] == e.shown[0]))
        code = ["module top;", *(f"  {d}" for d in decls), f"  {e.type} r[$];", "  int x[$];",
                "  byte y[$];",
                "  initial begin", *(f"    {c}" for c in lines.code), "  end", "endmodule"]
        yield (f"element_{e.name}", f"map, index and the locators on elements of {e.type}",
               "7.12 7.12.1 7.12.4 7.12.5", code, lines.expected)
    yield element_rows()
    yield element_handles()
    yield element_containers()
    yield nested_index()


def nested_index():
    """The index of an outer iterator, read after a method inside its clause."""
    lines = Lines()
    w = [5, 2, 4]
    inner = sum(v * k for k, v in enumerate(w))
    lines.add("w = '{5, 2, 4};", "q = '{3, 1, 2};", "f = '{7, 8, 9};", 's["a"] = 3;',
              's["ccc"] = 4;')
    lines.add("r = q.map(x) with (w.sum(y) with (y * y.index) * 10 + x.index);")
    lines.each("queue", "r", '" %0d", r[i]', [inner * 10 + k for k in range(3)])
    lines.add("r = q.map with (w.sum with (item * item.index) * 10 + item.index);")
    lines.each("one name", "r", '" %0d", r[i]', [inner * 10 + k for k in range(3)])
    lines.value("fixed", "f.sum(x) with (w.sum(y) with (y * y.index) + x * x.index)",
                3 * inner + 7 * 3 + 8 * 2 + 9 * 1)
    lines.value("associative", "s.sum(x) with (w.sum(y) with (y * y.index) + x.index().len())",
                2 * inner + 1 + 3)
    lines.add("r = q.find_index(x) with (w.sum(y) with (y * y.index) + x.index > %d);" % inner)
    lines.each("find_index", "r", '" %0d", r[i]', [1, 2])
    lines.value("three deep", "q.sum(x) with (f.sum(y) with (w.sum(z) with (z * z.index) + y.index)"
                " * 10 + x.index)", 3 * 10 * (3 * inner + 3 + 2 + 1) + 0 + 1 + 2)
    lines.value("between", "q.sum(x) with (x.index + w.sum(y) with (y.index) * 10 + x.index * 100)",
                sum(k + 30 + k * 100 for k in range(3)))
    code = ["module top;", "  int q[$], w[$], r[$];", "  int f[3:1];", "  int s[string];",
            "  initial begin", *(f"    {c}" for c in lines.code), "  end", "endmodule"]
    return ("index_after_nested", "the index of an iterator after a method inside its clause",
            "7.12 7.12.3 7.12.4 7.12.5", code, lines.expected)


def element_rows():
    """Elements that are rows of a two-dimensional fixed array."""
    rows = [[1, 2, 3], [6, 5, 4], [7, 0, 7]]
    keys = [1, 2, 3]
    lines = Lines()
    lines.add("a = '{'{1, 2, 3}, '{6, 5, 4}, '{7, 0, 7}};")

    def table(label, values):
        lines.each(label, "m", "\" %0d/%0d/%0d\", m[i][2], m[i][1], m[i][0]",
                   ["/".join(map(str, r)) for r in values])

    lines.add("m = a.map with (item);")
    table("rows", rows)
    lines.add("m = a.map(x) with (x.map(y) with (y * 10 + x.index * y.index));")
    table("nested index", [[v * 10 + keys[p] * (2 - c) for c, v in enumerate(r)]
                           for p, r in enumerate(rows)])
    lines.add("m = a.map with (a[4 - item.index]);")
    table("rows by index", list(reversed(rows)))
    lines.add("s = a.map with (item.sum());")
    lines.each("sums", "s", '" %0d", s[i]', [sum(r) for r in rows])
    lines.add("s = a.map with (item[item.index % 3]);")
    lines.each("selects", "s", '" %0d", s[i]', [r[2 - k % 3] for k, r in zip(keys, rows)])
    lines.add("x = a.find_index(r) with (r.sum() > 10);")
    lines.each("find_index", "x", '" %0d", x[i]', [k for k, r in zip(keys, rows) if sum(r) > 10])
    lines.add("x = a.find_last_index with (item[0] == 7);")
    lines.each("find_last_index", "x", '" %0d", x[i]', [3])
    lines.add("x = a.unique_index with (item[1] > 1);")
    lines.each("unique_index", "x", '" %0d", x[i]', [1, 3])
    lines.value("sum", "a.sum(r) with (r.sum(v) with (v * r.index))",
                sum(v * k for k, r in zip(keys, rows) for v in r))
    code = ["module top;", "  int a[1:3][2:0], m[1:3][2:0];", "  int s[1:3];", "  int x[$];",
            "  initial begin", *(f"    {c}" for c in lines.code), "  end", "endmodule"]
    return ("element_row", "map, index and the locators on the rows of a fixed array",
            "7.12 7.12.1 7.12.3 7.12.4 7.12.5", code, lines.expected)


def element_handles():
    """Events and chandles: identity and null only."""
    lines = Lines()
    lines.add("e[2] = null;", "c = e.map with (item);")
    lines.value("event", "c[0] == e[0], c[0] == e[1], c[2] == null", "1 0 1", "%b %b %b")
    lines.add("b = e.map with (item == null);")
    lines.each("event null", "b", '" %b", b[i]', [0, 0, 1])
    lines.add("x = e.find_index with (item != null);")
    lines.each("event find_index", "x", '" %0d", x[i]', [0, 1])
    lines.add("b = h.map with (item == null && item.index != 1);")
    lines.each("chandle", "b", '" %b", b[i]', [1, 0, 1])
    code = ["module top;", "  event e[3], c[3];", "  chandle h[3];", "  bit b[3];", "  int x[$];",
            "  initial begin", *(f"    {t}" for t in lines.code), "  end", "endmodule"]
    return ("element_handle", "map and the locators on events and chandles",
            "7.12 7.12.1 7.12.4 7.12.5", code, lines.expected)


def element_containers():
    """Elements that are queues or dynamic arrays."""
    data = [("a", [4, 1]), ("bb", []), ("c", [7, 7, 2])]
    lines = Lines()
    lines.add("q.push_back('{4, 1});", "q.push_back('{});", "q.push_back('{7, 7, 2});",
              's["c"] = new[3](\'{7, 7, 2});', 's["a"] = new[2](\'{4, 1});', 's["bb"] = new[0];')

    def lists(label, values):
        lines.add(f'$write("{label}:");',
                  'foreach (m[i]) begin $write(" %0d(", i); foreach (m[i][j]) $write("%0d,", '
                  'm[i][j]); $write(")"); end', '$display("");')
        lines.expected.append(f"{label}:" + "".join(
            f" {p}({''.join(f'{v},' for v in r)})" for p, r in enumerate(values)))

    lines.add("m = q.map(x) with (x.map(y) with (y + 10 * x.index + y.index));")
    lists("queues", [[v + 10 * p + c for c, v in enumerate(r)]
                     for p, (_, r) in enumerate(data)])
    lines.add("m = q.map with (item);", "m[0][0] = 99;")
    lists("copies", [[99, 1], [], [7, 7, 2]])
    lines.value("source kept", "q[0][0]", 4)
    lines.add("m = q.find(x) with (x.size() > 0 && x.index > 0);")
    lists("find", [[7, 7, 2]])
    lines.add("n = s.map with (item.sum() + item.size());")
    lines.each("keys", "n", '" %s=%0d", i, n[i]', [f"{k}={sum(r) + len(r)}" for k, r in data])
    lines.value("sum", "s.sum(x) with (x.sum(y) with (y * x.index().len()))",
                sum(v * len(k) for k, r in data for v in r))
    code = ["module top;", "  int q[$][$], m[$][$];", "  int s[string][];", "  int n[string];",
            "  initial begin", *(f"    {t}" for t in lines.code), "  end", "endmodule"]
    return ("element_container", "map and index on queues of queues and of dynamic arrays",
            "7.12 7.12.1 7.12.4 7.12.5", code, lines.expected)


# --- Places -------------------------------------------------------------------------

PLACE_ARRAYS = ["int f[2:0]", "int q[$]", "int s[string]"]


def place_body(lines, *, f="f", q="q", s="s"):
    """The same statements in every place, on arrays with these names."""
    fv, qv, sv = [5, 6, 7], [3, 1, 2], [("ab", 4), ("c", 9), ("d", 4)]
    if f:
        lines.add(f"{f} = '{{5, 6, 7}};", f"fr = {f}.map with (item * 10 + item.index);")
        lines.each("fixed", "fr", '" %0d", fr[i]', [v * 10 + 2 - p for p, v in enumerate(fv)])
        lines.value("fixed sum", f"{f}.sum(x) with (x * x.index)",
                    sum(v * (2 - p) for p, v in enumerate(fv)))
    lines.add(f"{q} = '{{3, 1, 2}};", f"qr = {q}.map(x) with (x - x.index);")
    lines.each("queue", "qr", '" %0d", qr[i]', [v - p for p, v in enumerate(qv)])
    lines.add(f"qr = {q}.find_first with (item.index == 1);")
    lines.each("queue find", "qr", '" %0d", qr[i]', [1])
    lines.add(f'{s}["d"] = 4;', f'{s}["ab"] = 4;', f'{s}["c"] = 9;',
              f"sr = {s}.map with (item + item.index().len());")
    lines.each("keys", "sr", '" %s=%0d", i, sr[i]', [f"{k}={v + len(k)}" for k, v in sv])
    lines.add(f"kr = {s}.find_index with (item == 4);")
    lines.each("keys find", "kr", '" %s", kr[i]', ["ab", "d"])
    lines.value("keys product", f"{s}.product()", 144)


RESULTS = ["int fr[2:0]", "int qr[$]", "int sr[string]", "string kr[$]"]


def place_files():
    def indented(items, pad):
        return [" " * pad + i for i in items]

    def decls(pad, prefix="", items=(*PLACE_ARRAYS, *RESULTS)):
        return [" " * pad + prefix + d + ";" for d in items]

    places = {}
    lines = Lines()
    place_body(lines)
    body = lines.code
    places["module_initial"] = ["module top;", *decls(2), "  initial begin", *indented(body, 4),
                                "  end", "endmodule"]
    places["final"] = ["module top;", *decls(2), "  final begin", *indented(body, 4), "  end",
                       "endmodule"]
    places["program"] = ["program prog;", *decls(2), "  initial begin", *indented(body, 4),
                         "  end", "endprogram", "module top;", "  prog p();", "endmodule"]
    places["generate"] = ["module top;", "  for (genvar g = 0; g < 1; g++) begin : gen",
                          *decls(4), "    initial begin", *indented(body, 6), "    end", "  end",
                          "endmodule"]
    places["package"] = ["package pkg;", *decls(2), "  function void run();", *indented(body, 4),
                         "  endfunction", "endpackage", "module top;", "  initial pkg::run();",
                         "endmodule"]
    places["interface"] = ["interface bus;", *decls(2), "  function void run();",
                           *indented(body, 4), "  endfunction", "endinterface", "module top;",
                           "  bus b();", "  initial b.run();", "endmodule"]
    for life in ("static", "automatic"):
        places[f"function_{life}"] = ["module top;", f"  function {life} void run();", *decls(4),
                                      *indented(body, 4), "  endfunction", "  initial run();",
                                      "endmodule"]
        places[f"task_{life}"] = ["module top;", f"  task {life} run();", *decls(4), "    #1;",
                                  *indented(body, 4), "  endtask", "  initial run();",
                                  "endmodule"]
    places["fork"] = ["module top;", "  initial fork", "    begin : branch",
                      *decls(6, "automatic "), "      #1;", *indented(body, 6), "    end",
                      "  join", "endmodule"]
    places["class_method"] = ["class worker;", "  function void run();", *decls(4),
                              *indented(body, 4), "  endfunction", "endclass", "module top;",
                              "  initial begin", "    automatic worker w = new;", "    w.run();",
                              "  end", "endmodule"]
    places["ref_argument"] = ["module top;", "  function automatic void run(",
                              *(f"      ref {d}," for d in PLACE_ARRAYS),
                              "      input int unused);", *decls(4, items=RESULTS),
                              *indented(body, 4), "  endfunction",
                              *decls(2), "  initial run(f, q, s, 0);", "endmodule"]
    for name, code in places.items():
        yield (f"place_{name}", f"map, index and the keys of an array in: {name.replace('_', ' ')}",
               "7.12 7.12.1 7.12.3 7.12.4 7.12.5", code, lines.expected)

    # Arrays elsewhere. A whole fixed array in an object, and any array behind
    # a virtual interface, is not supported yet.
    hier = Lines()
    place_body(hier, f="u.f", q="u.q", s="u.s")
    yield ("place_hierarchical", "map, index and the keys of arrays of another instance",
           "7.12 7.12.1 7.12.3 7.12.4 7.12.5",
           ["module sub;", *decls(2, items=PLACE_ARRAYS), "endmodule", "module top;", "  sub u();",
            *decls(2, items=RESULTS), "  initial begin", *indented(hier.code, 4), "  end",
            "endmodule"], hier.expected)
    prop = Lines()
    place_body(prop, f="", q="o.q", s="o.s")
    yield ("place_class_property", "map, index and the keys of arrays of an object",
           "7.12 7.12.1 7.12.3 7.12.4 7.12.5",
           ["class holder;", *decls(2, items=PLACE_ARRAYS[1:]), "endclass", "module top;",
            *decls(2, items=RESULTS), "  initial begin", "    automatic holder o = new;",
            *indented(prop.code, 4), "  end", "endmodule"], prop.expected)
    member = Lines()
    place_body(member, f="r.f", q="r.q", s="r.s")
    yield ("place_struct_member", "map, index and the keys of arrays that are members",
           "7.12 7.12.1 7.12.3 7.12.4 7.12.5",
           ["module top;", "  struct {", *decls(4, items=PLACE_ARRAYS), "  } r;",
            *decls(2, items=RESULTS), "  initial begin", *indented(member.code, 4), "  end",
            "endmodule"], member.expected)


# --- Uses of a result ------------------------------------------------------------------

FV = [4, 5, 6]
QV = [7, 8]


def use_files():
    """What takes the result. The clause counts its evaluations, so a use
    that lowers the call twice shows."""
    common = ["int f[3] = '{4, 5, 6};", "int q[$] = '{7, 8};", "int a[string];",
              "int calls;", "function int tick(int v);", "  calls++;", "  return v;",
              "endfunction"]
    fm, qm = "f.map with (tick(item + 1))", "q.map with (tick(item + 1))"
    am = "a.map with (tick(item + 1))"
    keys = ['a["y"] = 2;', 'a["x"] = 1;']
    uses = []

    def use(name, title, clause, decls, build, *, before=(), after=()):
        lines = Lines()
        build(lines)
        uses.append((f"use_{name}", f"map as {title}", f"7.12 7.12.5 {clause}",
                     [*before, "module top;", *(f"  {d}" for d in (*common, *decls)),
                      "  initial begin", *(f"    {c}" for c in lines.code), "  end", "endmodule",
                      *after], lines.expected))

    def count(lines, n):
        lines.value("evaluations", "calls", n)

    def blocking(lines):
        lines.add(*keys, f"g = {fm};", f"e = {qm};", f"b = {am};", f"e2 = {fm};", f"r = {fm};")
        lines.each("fixed", "g", '" %0d", g[i]', [5, 6, 7])
        lines.each("queue to dynamic", "e", '" %0d", e[i]', [8, 9])
        lines.each("keys", "b", '" %s=%0d", i, b[i]', ["x=2", "y=3"])
        lines.each("fixed to dynamic", "e2", '" %0d", e2[i]', [5, 6, 7])
        lines.each("fixed to queue", "r", '" %0d", r[i]', [5, 6, 7])
        count(lines, 13)

    use("blocking", "the source of blocking assignments", "7.6 10.4.1",
        ["int g[3], e[], e2[], r[$];", "int b[string];"], blocking)

    def nonblocking(lines):
        lines.add("g = '{0, 0, 0};", f"g <= {fm};", "f[0] = 50;")
        lines.each("before", "g", '" %0d", g[i]', [0, 0, 0])
        lines.add("#1;")
        lines.each("after", "g", '" %0d", g[i]', [5, 6, 7])
        count(lines, 3)

    use("nonblocking", "the source of a nonblocking assignment", "10.4.2", ["int g[3];"],
        nonblocking)

    def continuous(lines):
        lines.add("#1;")
        lines.each("first", "w", '" %0d", w[i]', [5, 7, 9])
        lines.add("f[1] = 20;", "#1;")
        lines.each("second", "w", '" %0d", w[i]', [5, 22, 9])
        lines.add("k = 3;", "#1;")
        lines.each("third", "w", '" %0d", w[i]', [7, 24, 11])

    use("continuous", "the source of a continuous assignment", "10.3.2",
        ["typedef logic [31:0] word_t;", "int k = 1;", "wire word_t w[3];",
         "assign w = f.map with (word_t'(item + k + item.index));"],
        continuous)

    def always_comb(lines):
        lines.add("#1;")
        lines.each("first", "g", '" %0d", g[i]', [4, 6, 8])
        lines.add("f[2] = 1;", "#1;")
        lines.each("second", "g", '" %0d", g[i]', [4, 6, 3])
        lines.add("k = 2;", "#1;")
        lines.each("third", "g", '" %0d", g[i]', [8, 11, 4])

    use("always_comb", "the source in an always_comb procedure", "9.2.2.2.1",
        ["int k = 1;", "int g[3];", "always_comb g = f.map with (item * k + item.index);"],
        always_comb)

    def initializer(lines):
        lines.each("module", "z", '" %0d", z[i]', [5, 6, 7])
        lines.add("begin", f"  automatic int v[3] = {fm};", f"  automatic int w[$] = {qm};",
                  '  $display("local: %0d %0d %0d, %0d %0d", v[0], v[1], v[2], w[0], w[1]);',
                  "end")
        lines.expected.append("local: 5 6 7, 8 9")
        count(lines, 5)

    use("initializer", "an initial value", "6.8 10.5", ["int z[3] = f.map with (item + 1);"],
        initializer)

    def argument(lines):
        lines.add(*keys)
        lines.value("fixed", f"t3({fm})", 507)
        lines.value("queue", f"tq({qm})", 208)
        lines.value("keys", f"ta({am})", 3)
        count(lines, 7)

    use("argument", "an input argument", "13.5",
        ["function automatic int t3(input int v[3]);", "  return v[0] * 100 + v[2];",
         "endfunction", "function automatic int tq(input int v[$]);",
         "  return v.size() * 100 + v[0];", "endfunction",
         "function automatic int ta(input int v[string]);", '  return v["y"];', "endfunction"],
        argument)

    def returned(lines):
        lines.add("g = mk3();", "r = mkq();")
        lines.each("fixed", "g", '" %0d", g[i]', [5, 6, 7])
        lines.each("queue", "r", '" %0d", r[i]', [8, 9])
        count(lines, 5)

    use("return", "a returned value", "13.4.1",
        ["typedef int a3_t[3];", "typedef int aq_t[$];", "int g[3], r[$];",
         "function automatic a3_t mk3();", f"  return {fm};", "endfunction",
         "function automatic aq_t mkq();", f"  return {qm};", "endfunction"], returned)

    def port(lines):
        lines.add("#1;")
        lines.value("first", "u.v[0], u.v[1], u.v[2]", "8 10 12", "%0d %0d %0d")
        lines.add("f[0] = 1;", "#1;")
        lines.value("second", "u.v[0], u.v[1], u.v[2]", "2 10 12", "%0d %0d %0d")

    use("port", "the connection of an input port", "23.3.3",
        ["sub u(.v(f.map with (item * 2)));"], port,
        after=["module sub(input int v[3]);", "endmodule"])

    def comparison(lines):
        lines.add("g = '{5, 6, 7};")
        lines.value("fixed", f"g == {fm}, {fm} != g", "1 0", "%b %b")
        lines.value("queue", f"({qm}) == q, ({qm}) !== q", "0 1", "%b %b")
        count(lines, 10)

    use("comparison", "an operand of equality", "11.4.5", ["int g[3];"], comparison)

    def conditional(lines):
        for c in (1, 0):
            lines.add(f"c = {c};", f"g = c ? {fm} : f;", f"r = c ? q : {qm};")
            lines.each(f"fixed {c}", "g", '" %0d", g[i]', [v + c for v in FV])
            lines.each(f"queue {c}", "r", '" %0d", r[i]', [v + 1 - c for v in QV])
        count(lines, 5)

    use("conditional", "an operand of the conditional operator", "11.4.11",
        ["bit c;", "int g[3], r[$];"], conditional)

    def concatenation(lines):
        lines.add(f"r = {{{qm}, 1, {fm}}};")
        lines.each("queue", "r", '" %0d", r[i]', [8, 9, 1, 5, 6, 7])
        count(lines, 5)

    use("concatenation", "an item of an unpacked array concatenation", "10.10", ["int r[$];"],
        concatenation)

    def pattern(lines):
        lines.add(f"m = '{{{fm}, f}};")
        lines.value("rows", "m[0][0], m[0][2], m[1][0]", "5 7 4", "%0d %0d %0d")
        lines.add(f"s = '{{{fm}, {qm}}};")
        lines.value("members", "s.v[1], s.w.size(), s.w[1]", "6 2 9", "%0d %0d %0d")
        count(lines, 8)

    use("pattern", "an item of an assignment pattern", "10.9",
        ["int m[2][3];", "struct { int v[3]; int w[$]; } s;"], pattern)

    def selects(lines):
        lines.add(*keys, "i = 2;")
        lines.value("fixed", f"{fm}[i]", 7)
        lines.value("queue", f"{qm}[1]", 9)
        lines.value("keys", f'{am}["y"]', 3)
        lines.add(f"h = {fm}[0:1];", f"r = {qm}[1:$];")
        lines.each("slice", "h", '" %0d", h[i]', [5, 6])
        lines.each("queue slice", "r", '" %0d", r[i]', [9])
        count(lines, 12)

    use("select", "the array of a select", "7.4.5 7.4.6 11.5",
        ["int i;", "int h[2], r[$];"], selects)

    def chained(lines):
        lines.add(f"r = {fm}.find with (item > 5);")
        lines.each("find", "r", '" %0d", r[i]', [6, 7])
        lines.add(f"g = {fm}.map(x) with (x * x.index);")
        lines.each("map", "g", '" %0d", g[i]', [0, 6, 14])
        lines.value("sum", f"{qm}.sum()", 17)
        lines.value("size", f"{qm}.size()", 2)
        count(lines, 10)

    use("method", "the array of another method", "7.12", ["int g[3], r[$];"], chained)

    def stream(lines):
        lines.add(f"v = {{>>{{{fm}}}}};")
        lines.value("stream", "v", "000000050000000600000007", "%h")
        count(lines, 3)

    use("stream", "an operand of a streaming concatenation", "11.4.14", ["bit [95:0] v;"], stream)

    def formatted(lines):
        lines.value("fixed", fm, "'{5, 6, 7}", "%p")
        lines.value("queue", qm, "'{8, 9}", "%p")
        count(lines, 5)

    use("format", "an argument of %p", "21.2.1.7", [], formatted)

    def methods(lines):
        lines.add(f"n.push_back({qm});")
        lines.value("push_back", "n.size(), n[0][1]", "1 9", "%0d %0d")
        lines.add(f"e = new[4]({qm});")
        lines.each("new", "e", '" %0d", e[i]', [8, 9, 0, 0])
        count(lines, 4)

    use("container", "an element pushed and the initial value of new[]", "7.5.1 7.10.2",
        ["int n[$][$], e[];"], methods)

    def event(lines):
        lines.add("fork", "  begin", "    @(ev iff q.map with (item + 1).size() == 3);",
                  '    $display("woken at %0d", $time);', "  end", "join_none", "#1 -> ev;",
                  "#1 q.push_back(1);", "-> ev;", "#1;")
        lines.expected.append("woken at 2")

    use("event_control", "a part of an event control", "9.4.2.3", ["event ev;"], event)

    def discarded(lines):
        lines.add(f"void'({qm});", f"void'({fm});")
        count(lines, 5)

    use("discarded", "a discarded result", "6.24.1 13.4.1", [], discarded)

    yield from uses


# --- Clauses that write ------------------------------------------------------------------

WRITE_ARRAYS = {
    # name: (dimension, indices)
    "fixed_up": ("[0:3]", [0, 1, 2, 3]),
    "fixed_down": ("[3:0]", [3, 2, 1, 0]),
    "dynamic": ("[]", [0, 1, 2, 3]),
    "queue": ("[$]", [0, 1, 2, 3]),
    "keys": ("[string]", ["a", "b", "c", "d"]),
}
WRITE_START = (1, 2, 6, 3)
HIT = 2


def write_file(array, suffix, build):
    """One design for an array: the clause writes at its first evaluation,
    and every later element and index is still that of the array at the
    start."""
    dim, keys = WRITE_ARRAYS[array]
    assoc, fixed = array == "keys", array.startswith("fixed")
    literal = quoted if assoc else str
    hit = literal(keys[HIT])
    writes = {"element": f"a[{hit}] = 40;"}
    after = {"element": [1, 2, 40, 3]}
    if fixed:
        writes["whole"], after["whole"] = "a = '{0, 0, 0, 0};", [0, 0, 0, 0]
    elif assoc:
        writes["size"] = f'begin a.delete({hit}); a["bb"] = 70; end'
        writes["whole"] = "a.delete();"
        after["size"], after["whole"] = [1, 2, 70, 3], []
    else:
        writes["size"] = ("a = new[2](a);" if array == "dynamic"
                          else "begin void'(a.pop_back()); void'(a.pop_back()); end")
        writes["whole"] = "a = '{9, 9};"
        after["size"], after["whole"] = [1, 2], [9, 9]
    lines = Lines()
    fill = [f"a[{literal(k)}] = {v};" for k, v in zip(keys, WRITE_START)] if assoc else \
        [f"a = '{{{', '.join(map(str, WRITE_START))}}};"]

    def start(write):
        lines.add(*(["a.delete();"] if assoc else []), *fill,
                  f"calls = 0; kind = {list(writes).index(write)};")

    def check(label, write, statement, name, show, items):
        start(write)
        lines.add(statement)
        lines.each(f"{write} {label}", name, show, items)
        lines.each(f"{write} {label} after", "a", '" %0d", a[i]', after[write])

    for write in writes:
        build(array, keys, write, check, start, lines)
    if suffix == "":
        # An increment in the clause itself.
        lines.add(*(["a.delete();"] if assoc else []), *fill)
        lines.value("increment sum", f"a.sum with (a[{hit}]++ * 0 + item)", sum(WRITE_START))
        lines.value("increment after", f"a[{hit}]", WRITE_START[HIT] + 4)
    code = ["module top;", f"  int a{dim}{f', m{dim}' if suffix else ''};", "  int r[$];",
            *(["  string x[$];"] if assoc and not suffix else []),
            "  int calls, kind;", "  function int touch(int v);", "    calls++;",
            "    if (calls == 1)", "      case (kind)",
            *(f"        {n}: {w}" for n, w in enumerate(writes.values())), "      endcase",
            "    return v;", "  endfunction", "  initial begin",
            *(f"    {c}" for c in lines.code), "  end", "endmodule"]
    return (f"write_{array}{suffix}", f"{'map' if suffix else 'methods'} on "
            f"{array.replace('_', ' ')} whose with clause writes the array",
            "7.12 7.12.4 7.12.5" if suffix else "7.12 7.12.1 7.12.3", code, lines.expected)


def write_methods(array, keys, write, check, start, lines):
    values = list(WRITE_START)
    for name in REDUCTIONS:
        check(name, write, f"r = '{{a.{name} with (touch(item) + 1)}};", "r", '" %0d", r[i]',
              [reduce(name, [v + 1 for v in values])])
    for name in ("min", "max"):
        check(name, write, f"r = a.{name} with (touch(item));", "r", '" %0d", r[i]',
              [values[p] for p in extreme(name, values)])
    if array != "keys":
        return  # The locators on these are in gen_with_clause_write_matrix.py.
    for name in (*FINDS, "unique", "unique_index"):
        if name.startswith("unique"):
            taken, text = distinct([v % 4 for v in values]), "touch(item) % 4"
        else:
            taken, text = found(name, [v > 2 for v in values])[0], "touch(item) > 2"
        if name.endswith("_index"):
            check(name, write, f"x = a.{name} with ({text});", "x", '" %s", x[i]',
                  [keys[p] for p in taken])
        else:
            check(name, write, f"r = a.{name} with ({text});", "r", '" %0d", r[i]',
                  [values[p] for p in taken])


def write_map(array, keys, write, check, start, lines):
    assoc = array == "keys"
    number = "item.index().len()" if assoc else "item.index"
    numbers = [len(k) if assoc else k for k in keys]
    check("map", write, f"m = a.map with (touch(item) * 2 + {number});", "m",
          '" %s=%0d", i, m[i]' if assoc else '" %0d=%0d", i, m[i]',
          [f"{k}={v * 2 + n}" for k, v, n in zip(keys, WRITE_START, numbers)])
    # The target is the array that the clause writes.
    start(write)
    lines.add("a = a.map with (touch(item) + 1);")
    lines.each(f"{write} map of itself", "a", '" %0d", a[i]', [v + 1 for v in WRITE_START])


def write_files():
    for array in WRITE_ARRAYS:
        yield write_file(array, "", write_methods)
        yield write_file(array, "_map", write_map)
    yield write_calls("", lambda lines, label, text: lines.value(label, f"a.sum with ({text})", 12))
    yield write_calls("_map", write_call_map)
    # A whole assignment gives the array new cells, so a walk that kept the old
    # ones would not see it. Writes of elements go to the cells themselves.
    yield write_calls("_cells", lambda lines, label, text: lines.value(
        label, f"a.sum with ({text})", 12), "foreach (a[i]) a[i] = 50;")
    yield write_calls("_cells_map", write_call_map, "foreach (a[i]) a[i] = 50;")
    yield write_taken()


def write_taken():
    """A container that the clause gives and then writes for the next element."""
    lines = Lines()
    lines.add("b = new;", "q = '{1, 2, 3};", "m = q.map(x) with (b.change(x).list);")
    lines.each("queue", "m", '" %0d/%0d", m[i][0], m[i][1]', ["11/20", "13/20", "16/20"])
    lines.add("n = q.map(x) with (b.change(x).names);")
    lines.each("associative", "n", '" %0d", n[i]["n"]', [1, 2, 3])
    lines.add("b = new;", 's["a"] = 5;', 's["b"] = 6;', "t = s.map(x) with (b.change(x).list);")
    lines.value("keys", 't["a"][0], t["b"][0]', "15 21", "%0d %0d")
    lines.add("b = new;", "q = q.find(x) with (b.change(x).list.size() == 2);")
    lines.each("find", "q", '" %0d", q[i]', [1, 2, 3])
    code = ["class box;", "  int list[$] = '{10, 20};", "  int names[string];",
            "  function box change(int v);", "    list[0] += v;", "    names[\"n\"] = v;",
            "    return this;", "  endfunction", "endclass",
            "module top;", "  int q[$], m[$][$];", "  int n[$][string];", "  int s[string];",
            "  int t[string][$];", "  box b;",
            "  initial begin", *(f"    {c}" for c in lines.code), "  end", "endmodule"]
    return ("write_taken_containers", "map of a container that the clause writes afterwards",
            "7.12 7.12.5", code, lines.expected)


def write_call_map(lines, label, text):
    lines.add(f"r = a.map with ({text});")
    lines.each(label, "r", '" %0d", r[i]', [1, 2, 6, 3])


def write_calls(suffix, check, change="a = '{50, 50, 50, 50, 50};"):
    """The writes that a call hides: a virtual method whose override writes,
    a method of the object that holds the array, a ref argument, and the
    constructor of a new object."""
    lines = Lines()
    forms = [("virtual", "o.look(item)"), ("nested", "outer(item)"), ("ref", "bump(a[2], item)"),
             ("constructor", "made(item)"), ("property", "made_property(item)"),
             ("pop", "(a.pop_back() * 0 + item)")]
    for label, text in forms:
        lines.add("a = '{1, 2, 6, 3};", "once = 0;")
        check(lines, label, text)
    # Reading methods in the clause write nothing.
    lines.add("a = '{1, 2, 6, 3};")
    check(lines, "reads", "(item + a.size() - a.sum() + 8)")
    code = ["package state;", "  int a[$];", "  bit once;", "  function void change();",
            "    if (!once) begin", "      once = 1;", f"      {change}",
            "    end", "  endfunction", "endpackage",
            "class base;", "  virtual function int look(int v);", "    return v;",
            "  endfunction", "endclass",
            "class derived extends base;", "  virtual function int look(int v);",
            "    state::change();", "    return v;", "  endfunction", "endclass",
            "class maker;", "  int v;", "  function new(int i);", "    state::change();",
            "    v = i;", "  endfunction", "endclass",
            "class holder;", "  static function int changed();", "    state::change();",
            "    return 0;", "  endfunction", "  int v = changed();", "endclass",
            "module top;", "  import state::*;", "  int r[$];", "  base o;",
            "  function automatic int outer(int v);", "    return inner(v);", "  endfunction",
            "  function automatic int inner(int v);", "    change();", "    return v;",
            "  endfunction",
            "  function automatic int bump(ref int cell_, input int v);", "    cell_ += 100;",
            "    return v;", "  endfunction",
            "  function automatic int made(int v);", "    maker m = new(v);", "    return m.v;",
            "  endfunction",
            "  function automatic int made_property(int v);", "    holder h = new;",
            "    return v + h.v;", "  endfunction",
            "  initial begin", "    automatic derived d = new;", "    o = d;",
            *(f"    {c}" for c in lines.code), "  end", "endmodule"]
    use_map = suffix.endswith("_map")
    return (f"write_calls{suffix}", f"{'map' if use_map else 'methods'} whose with clause writes "
            f"the {'elements' if 'cells' in suffix else 'array'} through a call",
            f"7.12 {'7.12.5' if use_map else '7.12.3'} 8.20", code,
            lines.expected)


# --- Arrays of structures -------------------------------------------------------------------

RECORDS = ((4, "d", 1), (7, "b", 0), (4, "d", 1), (2, "c", 0))


RECORD_ARRAYS = {
    "queue": ("[$]", [0, 1, 2, 3]),
    "dynamic": ("[]", [0, 1, 2, 3]),
    "fixed": ("[4:1]", [4, 3, 2, 1]),
    "keys": ("[string]", ["k", "kk", "l", "m"]),
}


def record_file(source, suffix, build):
    dim, keys = RECORD_ARRAYS[source]
    literal = quoted if source == "keys" else str
    lines = Lines()
    order = (1, 3, 0, 2) if source == "keys" else range(4)
    if source == "queue":
        lines.add(*(f'a.push_back(\'{{{n}, "{s}", \'{{{b}, 0}}}});' for n, s, b in RECORDS))
    else:
        if source == "dynamic":
            lines.add("a = new[4];")
        lines.add(*(f'a[{literal(keys[p])}] = \'{{{RECORDS[p][0]}, "{RECORDS[p][1]}", '
                    f"'{{{RECORDS[p][2]}, 0}}}};" for p in order))

    def records(label, target, rows):
        lines.each(label, target, f'" %0d%s%b", {target}[i].n, {target}[i].s, {target}[i].t.x',
                   [f"{n}{s}{b}" for n, s, b in rows])

    build(source, keys, lines, records)
    text = "\n".join(lines.code)
    code = ["module top;", "  typedef struct { bit x; bit y; } flags_t;",
            "  typedef struct { int n; string s; flags_t t; } rec_t;", f"  rec_t a{dim};",
            *([f"  rec_t m{dim};", f"  int v{dim};"] if "m = " in text else []),
            "  rec_t r[$], d[];", f"  {'string' if source == 'keys' else 'int'} x[$];"]
    if "mk(" in text:
        code += ["  function automatic rec_t mk(int n);", "    mk.n = n * 2;", '    mk.s = "mk";',
                 "    mk.t = '{1, 0};", "  endfunction"]
    if "touch(" in text:
        code += ["  bit once;", "  function int touch(int n);",
                 f"    if (!once) a[{literal(keys[3])}].n = 90;", "    once = 1;", "    return n;",
                 "  endfunction"]
    code += ["  initial begin", *(f"    {c}" for c in lines.code), "  end", "endmodule"]
    return (f"record_{source}{suffix}", f"{'map' if 'map' in suffix else 'methods'} on an array "
            f"of structures: {source}",
            {"": "7.2 7.12 7.12.1 7.12.3", "_index": "7.2 7.12 7.12.1 7.12.3 7.12.4"}.get(
                suffix, "7.2 7.12 7.12.4 7.12.5"), code, lines.expected)


def record_methods(source, keys, lines, records):
    for target, kind in {"r": "queue", "d": "dynamic"}.items():
        for name in ("find", "find_first", "find_last"):
            taken, _ = found(name, [n > 2 for n, _, _ in RECORDS])
            lines.add(f"{target} = a.{name} with (item.n > 2);")
            records(f"{name} to {kind}", target, [RECORDS[p] for p in taken])
        for name in ("min", "max"):
            lines.add(f"{target} = a.{name} with (item.s);")
            records(f"{name} to {kind}", target,
                    [RECORDS[p] for p in extreme(name, [s for _, s, _ in RECORDS])])
        lines.add(f"{target} = a.unique with (item.t.x);")
        records(f"unique to {kind}", target,
                [RECORDS[p] for p in distinct([b for _, _, b in RECORDS])])
    show = '" %s", x[i]' if source == "keys" else '" %0d", x[i]'
    for name in ("find_index", "find_first_index", "find_last_index"):
        taken, _ = found(name, [s == "d" for _, s, _ in RECORDS])
        lines.add(f'x = a.{name} with (item.s == "d");')
        lines.each(name, "x", show, [keys[p] for p in taken])
    lines.add("x = a.unique_index with (item.n);")
    lines.each("unique_index", "x", show,
               [keys[p] for p in distinct([n for n, _, _ in RECORDS])])
    lines.value("sum", "a.sum with (item.n)", sum(n for n, _, _ in RECORDS))
    # The results are independent of the array.
    literal = quoted if source == "keys" else str
    lines.add("r = a.find with (item.n == 7);", "r[0].n = 70;", "r[0].t.x = 1;")
    at = literal(keys[1])
    lines.value("independent", f"a[{at}].n, a[{at}].t.x", "7 0", "%0d %b")
    # The clause writes the array.
    lines.add("once = 0;", "r = a.find with (touch(item.n) > 3);")
    records("write find", "r", [x for x in RECORDS if x[0] > 3])
    lines.value("write after", f"a[{literal(keys[3])}].n", 90)


def record_index(source, keys, lines, records):
    number = "item.index().len()" if source == "keys" else "item.index"
    numbers = [len(k) if source == "keys" else k for k in keys]
    for name in ("find", "find_first", "find_last"):
        taken, _ = found(name, [n + k > 6 for (n, _, _), k in zip(RECORDS, numbers)])
        lines.add(f"r = a.{name} with (item.n + {number} > 6);")
        records(name, "r", [RECORDS[p] for p in taken])
    for name in ("min", "max"):
        lines.add(f"r = a.{name} with (item.n * {number});")
        taken = extreme(name, [n * k for (n, _, _), k in zip(RECORDS, numbers)])
        records(name, "r", [RECORDS[p] for p in taken])
    lines.value("sum", f"a.sum with (item.n * {number})",
                sum(n * k for (n, _, _), k in zip(RECORDS, numbers)))


def record_map(source, keys, lines, records):
    number = "item.index().len()" if source == "keys" else "item.index"
    numbers = [len(k) if source == "keys" else k for k in keys]
    lines.add("m = a.map with (item);")
    records("map", "m", RECORDS)
    lines.add(f'm = a.map with (rec_t\'{{item.n + {number}, {{item.s, "!"}}, '
              "'{item.t.y, item.t.x}});")
    records("map to new", "m", [(n + k, s + "!", 0) for (n, s, _), k in zip(RECORDS, numbers)])
    lines.add("m = a.map with (mk(item.n));")
    records("map to call", "m", [(n * 2, "mk", 1) for n, _, _ in RECORDS])
    lines.add("v = a.map with (item.n * 2);")
    lines.each("map to int", "v", '" %0d", v[i]', [n * 2 for n, _, _ in RECORDS])
    lines.add("once = 0;", 'm = a.map with (rec_t\'{touch(item.n), "w", \'{1, 1}});')
    records("write map", "m", [(n, "w", 1) for n, _, _ in RECORDS])


def record_files():
    for source in RECORD_ARRAYS:
        yield record_file(source, "", record_methods)
        yield record_file(source, "_index", record_index)
        yield record_file(source, "_map", record_map)
    yield record_map_from()


def record_map_from():
    """map from single values to structures, and back."""
    lines = Lines()
    lines.add("q = '{7, 8};", 'a["y"] = 2;', 'a["x"] = 1;', "f = '{4, 5};",
              "rq = q.map with (rec_t'{item, item.index});",
              "ra = a.map with (rec_t'{item, item.index().len()});",
              "rf = f.map with (rec_t'{item, item.index});")
    for target, items in (("rq", ["7/0", "8/1"]), ("rf", ["4/2", "5/1"])):
        lines.each(target, target, f'" %0d/%0d", {target}[i].a, {target}[i].b', items)
    lines.each("ra", "ra", '" %s:%0d/%0d", i, ra[i].a, ra[i].b', ["x:1/1", "y:2/1"])
    code = ["module top;", "  typedef struct { int a; int b; } rec_t;", "  int q[$];",
            "  int a[string];", "  int f[2:1];", "  rec_t rq[$];", "  rec_t ra[string];",
            "  rec_t rf[2:1];", "  initial begin", *(f"    {c}" for c in lines.code), "  end",
            "endmodule"]
    return ("record_map_from_int", "map from int elements to structures", "7.12 7.12.5 7.2", code,
            lines.expected)


# --- Illegal neighbours -------------------------------------------------------------------------

ILLEGAL = [
    ("unique_structures", "structures have no relational operators, so unique needs a with "
     "clause (7.12.1)", "7.12.1 11.4.4",
     ["typedef struct { int n; int m; } rec_t;", "rec_t a[$], r[$];"], "r = «»a.unique;",
     "'unique' needs a 'with' expression whose type has the relational operators (7.12.1)"),
    ("unique_index_structures", "structures have no relational operators, so unique_index needs "
     "a with clause (7.12.1)", "7.12.1 11.4.4",
     ["typedef struct { int n; int m; } rec_t;", "rec_t a[2];", "int x[$];"],
     "x = «»a.unique_index;",
     "'unique_index' needs a 'with' expression whose type has the relational operators (7.12.1)"),
    ("unique_index_rows", "rows have no relational operators, so unique_index needs a with "
     "clause (7.12.1)", "7.12.1 11.4.4",
     ["int a[2][3], x[$];"], "x = «»a.unique_index;",
     "'unique_index' needs a 'with' expression whose type has the relational operators (7.12.1)"),
    ("index_two_arguments", "index takes one argument (7.12.4)", "7.12.4",
     ["int a[$], r[$];"], "r = a.map with (item.index(«»1, 2));",
     "too many arguments for 'index'; expected 1 but 2 were provided"),
    ("item_outside", "item is known in the with clause only (7.12)", "7.12",
     ["int a[$], n;"], "n = «»item.index;", "use of undeclared identifier 'item'"),
    ("index_of_wildcard", "the array has a wildcard index type (7.12.4)", "7.8.1 7.12.4",
     ["int a[*], r[$];"], "r = a.find with («»item.index == 1);",
     "'index' cannot be called with an associative array with wildcard index type"),
    ("unique_key_structure", "a structure as the with value has no relational operators "
     "(7.12.1)", "7.12.1 11.4.4",
     ["typedef struct { int n; int m; } rec_t;", "int a[string], r[$];"],
     "r = «»a.unique with (rec_t'{item, 1});",
     "'unique' needs a 'with' expression whose type has the relational operators (7.12.1)"),
    ("map_without_with", "map has no with clause (7.12.5)", "7.12.5",
     ["int a[$], r[$];"], "r = «»a.map;",
     "'map' requires 'with' expression for searching"),
    ("map_element_type", "a string is no element of a queue of int (7.12.5, 7.6)", "7.6 7.12.5",
     ["int a[$], r[$];"], 'r «»= a.map with ("text");',
     "no implicit conversion from 'bit[31:0]$[$]' to 'int$[$]'; explicit conversion exists, are "
     "you missing a cast?"),
    ("map_range", "the sizes of the fixed arrays differ (7.12.5, 7.6)", "7.6 7.12.5",
     ["int a[3], r[4];"], "r «»= a.map with (item);",
     "value of type 'int$[3]' cannot be assigned to type 'int$[4]'"),
    ("map_keys", "the index types differ (7.12.5, 7.9.9)", "7.9.9 7.12.5",
     ["int a[string], r[int];"], "r «»= a.map with (item);",
     "value of type 'int$[string]' cannot be assigned to type 'int$[int]'"),
]


def generated():
    yield from walk_files()
    yield from element_files()
    yield from place_files()
    yield from use_files()
    yield from write_files()
    yield from record_files()


def header(name, title, clauses, extra, kind="simulation"):
    return ["/*", f":name: {PREFIX}{name}", f":description: {title}", ":tags: arrays",
            f":type: {kind}", f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_array_map_index_matrix.py@{VERSION}", ":top_module: top", *extra,
            "*/", "// Generated by tools/gen_array_map_index_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for name, title, clauses_, code, expected in generated():
        text = header(name, title, clauses_, [f":expected_stdout: @{PREFIX}{name}.expected"])
        out[f"{PREFIX}{name}.sv"] = "\n".join(text + code) + "\n"
        out[f"{PREFIX}{name}.expected"] = "\n".join(expected) + "\n"
    for name, why, clauses_, decls, statement, error in ILLEGAL:
        body = ["module top;", *(f"  {d}" for d in decls), f"  initial {statement}", "endmodule"]
        extra = [f":should_fail_because: {why}", ":expected_error: @"]
        text = header(f"illegal_{name}", f"illegal: {why}", clauses_, extra, "elaboration") + body
        line = next(n for n, t in enumerate(text, 1) if "«»" in t)
        column = text[line - 1].index("«»") + 1
        text[line - 1] = text[line - 1].replace("«»", "")
        place = text.index(":expected_error: @")
        text[place] = f":expected_error: {line}:{column}: error: {error}"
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
