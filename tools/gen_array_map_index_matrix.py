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
- the type that unique compares has the relational operators.

The parts, each covering pairs of axes:
- <array>_<methods>: the array (its range or key type; also empty) x the
  methods, with the number of evaluations of the clause;
- <array>_index: the same arrays x the methods with clauses of item.index;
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


def write_files():
    for array in WRITE_ARRAYS:
        yield write_file(array, "", write_methods)
    yield write_calls("", lambda lines, label, text: lines.value(label, f"a.sum with ({text})", 12))


def write_calls(suffix, check):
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
            "    if (!once) begin", "      once = 1;", "      a = '{50, 50, 50, 50, 50};",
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
    return (f"write_calls{suffix}", f"{'map' if suffix else 'methods'} whose with clause writes "
            "the array through a call", f"7.12 {'7.12.5' if suffix else '7.12.3'} 8.20", code,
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


def record_files():
    for source in RECORD_ARRAYS:
        yield record_file(source, "", record_methods)
        yield record_file(source, "_index", record_index)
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
]


def generated():
    yield from walk_files()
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
