#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of assignment patterns and defaults of associative arrays
(docs/notes/uvm-library-forms-proposal.md, B1; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_associative_default_matrix.py           # writes the files
  tools/gen_associative_default_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.8.6, 7.8.7, 7.9.2, 7.9.9, 7.9.11; SIR_SPEC.md 4.3):
- a pattern replaces the entries of its target and what a missing key reads: its default, or the
  default of the element type when it names none;
- the default is not an entry: size(), exists() and foreach do not see it, and a read of a missing
  key gives it without a warning and without making an entry;
- another array gives its entries only, so its target keeps the default it has;
- delete() and delete(key) keep the default; a ref argument is the array itself;
- an increment or a write to a part of a missing entry begins with the default.

Each design does the same steps on an array and prints, after each, its size, the element of one
key and of a missing key. This script computes the lines from a model of the rules.

The axes: the place of the array (module, automatic, class property, static property, element of a
queue, element of a fixed-size array, ref argument) x the key type x the element type; the steps
are in every design. The missing key of an array without a default is read in designs of their own,
which expect the warning."""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "containers"
PREFIX = "associative_default_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it whenever they change.
VERSION = 1

# name: (the declarations, where the declarations go, the name of the array)
PLACES = ("module", "automatic", "property", "static_property", "queue", "fixed", "ref")
# name: (the key type, three keys: two that get entries and one that stays missing)
KEYS = {"string": ("string", ('"a"', '"b"', '"none"')), "int": ("int", ("-2", "7", "100")),
        "vector": ("bit [7:0]", ("8'd1", "8'd200", "8'd50")),
        "enum": ("colour_t", ("RED", "GREEN", "BLUE"))}
# name: (the element type, the format, the source of the value v, what it prints)
ELEMENTS = {
    "int": ("int", "%0d", lambda v: str(v), lambda v: str(v)),
    "logic": ("logic [7:0]", "%0d", lambda v: f"8'd{v}", lambda v: str(v)),
    "string": ("string", "%s", lambda v: f'"s{v}"', lambda v: f"s{v}"),
    "record": ("rec_t", "%0d/%s", lambda v: f"rec_t'{{n:{v}, s:\"r{v}\"}}", lambda v: f"{v}/r{v}"),
    "packed": ("pair_t", "%0d/%0d", lambda v: f"pair_t'{{hi:{v % 16}, lo:3}}", lambda v: f"{v % 16}/3"),
}
TYPES = ["typedef enum bit [1:0] {RED, GREEN, BLUE} colour_t;",
         "typedef struct { int n; string s; } rec_t;",
         "typedef struct packed { bit [3:0] hi, lo; } pair_t;"]


class Array:
    """The model: the entries, by key, and what a missing key reads."""

    def __init__(self):
        self.entries, self.default = {}, None

    def pattern(self, entries, default=None):
        self.entries, self.default = dict(entries), default

    def assign(self, other):
        self.entries = dict(other.entries)


def steps(key, element):
    """The statements on m, with @m for the array and @o for a second one, and the lines."""
    _, (first, second, absent) = KEYS[key]
    kind, form, source, printed = ELEMENTS[element]
    m, o = Array(), Array()
    lines, expected = [], []
    parts = {"record": lambda x: f"{x}.n, {x}.s", "packed": lambda x: f"{x}.hi, {x}.lo"}
    value = parts.get(element, lambda x: x)

    def show(label, *keys):
        shown = [(k, m.entries.get(k, m.default)) for k in keys]
        lines.append(f'$display("{label} %0d %0d' + f" {form}" * len(shown) + '", @m.size(), '
                     f"@m.exists({absent})" + "".join(f", {value(f'@m[{k}]')}" for k, _ in shown)
                     + ");")
        expected.append(f"{label} {len(m.entries)} {int(absent in m.entries)}"
                        + "".join(" " + printed(v) for _, v in shown))

    def pattern(target, name, entries, default=None):
        target.pattern(entries, default)
        items = [f"{k}:{source(v)}" for k, v in entries.items()]
        if default is not None:
            items.append(f"default:{source(default)}")
        lines.append(f"{name} = '{{{', '.join(items)}}};")

    pattern(m, "@m", {}, 5)
    show("default", first, absent)
    pattern(m, "@m", {second: 1, first: 2}, 6)
    show("entries", first, second, absent)
    pattern(o, "@o", {first: 3}, 9)
    lines.append("@m = @o;")
    m.assign(o)
    show("array", first, second, absent)
    lines.append(f"@m.delete({first});")
    del m.entries[first]
    show("delete_key", first, absent)
    pattern(o, "@o", {second: 4})
    lines.append("@m = @o;")
    m.assign(o)
    lines.append("@m.delete();")
    m.entries = {}
    show("delete", first, absent)
    if element == "int":
        lines.append(f"@m[{first}]++; @m[{second}] += 10;")
        m.entries = {first: m.default + 1, second: m.default + 10}
        show("increment", first, second, absent)
    elif element == "record":
        # The rest of the new entry is the default's.
        lines.append(f"@m[{first}].n = 70;")
        lines.append(f'$display("part %0d %0d/%s", @m.size(), {value(f"@m[{first}]")});')
        expected.append(f"part 1 70/r{m.default}")
    pattern(m, "@m", {first: 8, second: 7})
    show("no_default", first, second)
    # The pattern reads the array that it replaces.
    lines.append(f"@m = '{{{second}:@m[{first}], default:@m[{second}]}};")
    m.pattern({second: 8}, 7)
    show("self", second, absent)
    lines.append('count = 0; foreach (@m[k]) count++; $display("foreach %0d", count);')
    expected.append("foreach 1")
    return lines, expected


def design(place, key, element):
    index, kind = KEYS[key][0], ELEMENTS[element][0]
    lines, expected = steps(key, element)
    name = {"property": "b.m", "static_property": "box::m", "queue": "q[1]", "fixed": "f[1]"}.get(
        place, "m")
    body = [line.replace("@m", name).replace("@o", "o") for line in lines]
    alias = f"typedef {kind} table_t[{index}];"
    head = [*TYPES, alias]
    declare = {"module": ["table_t m;"], "automatic": ["automatic table_t m;"],
               "queue": ["table_t q[$];"], "fixed": ["table_t f[3];"]}.get(place, [])
    if place in ("property", "static_property"):
        static = "static " if place == "static_property" else ""
        head += ["class box;", f"  {static}table_t m;", "endclass"]
    text = [*head, "module top;", "  table_t o;", "  int count;"]
    if place == "ref":
        text += ["  table_t held;", "  task automatic run(ref table_t m);",
                 *("    " + line for line in body), "  endtask", "  initial begin", "    run(held);",
                 '    $display("actual %0d", held.size());', "  end"]
        expected.append("actual 1")
    else:
        inside = place == "automatic"
        text += [f"  {d}" for d in declare if not inside]
        text += ["  box b = new;"] if place == "property" else []
        text += ["  initial begin", *(f"    {d}" for d in declare if inside)]
        text += ["    q.push_back(o); q.push_back(o);"] if place == "queue" else []
        text += [*("    " + line for line in body), "  end"]
    return [*text, "endmodule"], expected


def header(name, description, lrm, more=()):
    return ["/*", f":name: {name}", f":description: {description}",
            ":tags: arrays associative pattern", ":type: simulation", f":lrm: 1800-2023 {lrm}",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_associative_default_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", *more, "*/",
            "// Generated by tools/gen_associative_default_matrix.py; change the generator, not "
            "this file."]


def cells():
    """The places with string keys and int elements, the keys and the elements in a module, and
    the elements in the places whose arrays the heap holds."""
    out = [(place, "string", "int") for place in PLACES]
    out += [("module", key, "int") for key in KEYS if key != "string"]
    out += [(place, "string", element) for place in ("module", "automatic", "property")
            for element in ELEMENTS if element != "int"]
    return out


def files():
    out = {}

    def add(name, text, expected, stderr=None):
        out[name + ".sv"] = "\n".join(text) + "\n"
        out[name + ".expected"] = "\n".join(expected) + "\n"
        if stderr is not None:
            out[name + ".stderr"] = stderr

    for place, key, element in cells():
        name = f"{PREFIX}{place}_{key}_{element}"
        text, expected = design(place, key, element)
        add(name, [*header(name, f"Patterns and defaults of an associative array: {place}, "
                           f"{key} keys, {element} elements",
                           "7.8.6 7.8.7 7.9.2 7.9.9 7.9.11"), *text], expected)
    for name, text, expected, clauses in uses():
        add(PREFIX + name, [*header(PREFIX + name, f"A pattern of an associative array: "
                                    f"{name.replace('_', ' ')}", clauses), *text], expected)
    # An array without a default gives the warning of 7.8.6, also after a pattern took it away;
    # an array with one gives none.
    for case, last in (("never", "m = '{\"a\":1};"),
                       ("taken", "m = '{default:4}; $display(\"%0d\", m[\"x\"]); m = '{\"a\":1};"),
                       ("copied", "o = '{\"a\":1, default:4}; m = o;"),
                       ("argument", "o = '{default:4}; read(o);")):
        name = f"{PREFIX}none_{case}"
        text = [*header(name, "A missing key of an associative array without a default",
                        "7.8.6 7.9.9 7.9.11", [f":expected_stderr: @{name}.stderr"]),
                "module top;", "  int m[string], o[string];",
                "  task automatic read(input int m[string]);", '    $display("%0d", m["none"]);',
                "  endtask", "  initial begin", f"    {last}",
                *([] if case == "argument" else ["    read(m);"]), "  end", "endmodule"]
        line = text.index('    $display("%0d", m["none"]);') + 1
        add(name, text, ["4", "0"] if case == "taken" else ["0"],
            f"{name}.sv:{line}:21: warning: read of a nonexistent associative array entry\n")
    return out


def uses():
    """Where a pattern is a value: declarations, arguments, results, other patterns, properties."""
    table = "typedef int table_t[string];"
    yield ("declarations", [table, "class box;", "  table_t p = '{\"a\":1, default:2};",
                            "  static table_t s = '{default:3};", "endclass", "module top;",
                            "  table_t v = '{\"a\":4, default:5};", "  box b = new;",
                            "  task automatic run(int n);", "    table_t l = '{\"a\":n, default:n + 1};",
                            '    $display("%0d %0d", l["a"], l["z"]);', "    l[\"z\"] = 0;",
                            "  endtask", "  initial begin", "    static table_t t = '{default:6};",
                            '    $display("%0d %0d", b.p["a"], b.p["z"]);',
                            '    $display("%0d %0d %0d", box::s["z"], v["a"], v["z"]);',
                            '    $display("%0d", t["z"]);', "    run(7); run(8);", "  end",
                            "endmodule"],
           ["1 2", "3 4 5", "6", "7 8", "8 9"], "6.8 7.9.11 8.7")
    yield ("constants", ["package p;", f"  {table}", "  localparam table_t K = '{\"a\":1, default:2};",
                         "endpackage", "module sub #(parameter p::table_t P = '{default:3}) ();",
                         "  string s = \"z\";", '  initial #1 $display("%0d %0d", P["b"], P[s]);',
                         "endmodule", "module top;", "  typedef struct { int n; string s; } key_t;",
                         "  localparam int R[key_t] = '{key_t'{1, \"x\"}:7, default:8};",
                         "  p::table_t v = p::K;", "  key_t k = '{1, \"x\"};",
                         "  sub #(.P('{\"b\":4, default:5})) one();", "  sub two();", "  initial begin",
                         '    $display("%0d %0d %0d", p::K["a"], v["a"], v["z"]);',
                         '    $display("%0d", R[k]); k.n = 2; $display("%0d", R[k]);', "  end",
                         "endmodule"],
           ["1 1 2", "7", "8", "4 5", "3 3"], "6.20.2 7.9.11")
    yield ("arguments", [table, "module top;", "  table_t a, b;",
                         "  function automatic int read(input table_t t); return t[\"z\"]; endfunction",
                         "  function automatic table_t make(int n); return '{\"r\":n, default:n}; "
                         "endfunction",
                         "  function automatic void fill(output table_t t); t = '{default:12}; "
                         "endfunction",
                         "  function automatic void both(inout table_t t); t = '{\"i\":t[\"z\"]}; "
                         "endfunction",
                         "  initial begin", '    $display("%0d", read(\'{default:10}));',
                         "    a = '{default:11};",
                         "    // The result is another array: its entries only.", "    a = make(3);",
                         '    $display("%0d %0d %0d", a["r"], a["z"], a.size());',
                         "    // The formal is the array that is copied out.", "    fill(a);",
                         '    $display("%0d %0d", a["z"], a.size());', "  end", "endmodule"],
           ["10", "3 11 1", "11 0"], "7.9.9 7.9.11 13.5.1")
    yield ("nested", [table, "typedef table_t nest_t[int];", "module top;", "  nest_t m, c;",
                      "  table_t q[$];", "  table_t f[2];", "  initial begin",
                      "    m = '{1:'{\"a\":1, default:2}, 3:'{\"b\":3}, default:'{\"c\":4, default:5}};",
                      '    $display("%0d %0d %0d", m[1]["a"], m[1]["z"], m[3]["b"]);',
                      '    $display("%0d %0d %0d", m[9]["c"], m[9]["z"], m.size());',
                      "    m[9][\"n\"] = 6;",
                      '    $display("%0d %0d %0d %0d", m[9]["n"], m[9]["c"], m[9]["z"], m.size());',
                      "    // Whole arrays are elements here, copied with their defaults.",
                      "    c = m;", '    $display("%0d %0d", c[1]["z"], c[9]["z"]);',
                      "    c[1] = m[3];", '    $display("%0d %0d %0d", c[1]["b"], c[1]["z"], c[1].size());',
                      "    q = '{'{default:7}, m[1]};", "    f = '{'{default:8}, '{\"a\":9, default:10}};",
                      '    $display("%0d %0d %0d %0d", q[0]["z"], f[0]["z"], f[1]["a"], f[1]["z"]);',
                      "  end", "endmodule"],
           ["1 2 3", "4 5 2", "6 4 5 3", "2 5", "3 2 1", "7 8 9 10"], "7.8.6 7.9.9 7.9.11")
    yield ("objects", [table, "class box;", "  table_t m = '{\"a\":1, default:2};", "endclass",
                       "module top;", "  box one, two;", "  initial begin", "    one = new;",
                       "    one.m[\"b\"] = 3;", "    two = new one;", "    one.m = '{default:4};",
                       '    $display("%0d %0d %0d", one.m["z"], two.m["z"], two.m.size());',
                       "    two.m[\"z\"] += 1;", '    $display("%0d %0d", two.m["z"], one.m.size());',
                       "    one.m = two.m;", '    $display("%0d %0d", one.m["y"], one.m.size());',
                       "  end", "endmodule"],
           ["4 2 2", "3 0", "4 3"], "7.9.9 7.9.11 8.12")
    yield ("nonblocking", [table, "module top;", "  table_t a, b;", "  table_t f[2];",
                           "  initial begin", "    a = '{default:1}; b = '{\"b\":2, default:3};",
                           "    a <= b; f[1] <= '{\"f\":4, default:5};",
                           '    $display("%0d %0d", a.size(), f[1].size());',
                           '    #1 $display("%0d %0d %0d", a["b"], a["z"], a.size());',
                           '    $display("%0d %0d", f[1]["f"], f[1]["z"]);',
                           "    a <= '{\"c\":6, default:7}; f[1] <= a;",
                           '    #1 $display("%0d %0d %0d", a["c"], a["z"], a.size());',
                           '    $display("%0d %0d %0d", f[1]["b"], f[1]["z"], f[1].size());',
                           "    a <= #2 '{default:8};", '    #1 $display("%0d", a["z"]);',
                           '    #2 $display("%0d %0d", a["z"], a.size());', "  end", "endmodule"],
           ["0 0", "2 1 1", "4 5", "6 7 1", "2 5 1", "7", "8 0"], "7.9.9 7.9.11 10.4.2")
    yield ("conditional", [table, "module top;", "  table_t a, b;", "  logic c;", "  initial begin",
                           "    b = '{\"b\":1, default:2};", "    a = '{default:3};", "    c = 1;",
                           "    a = c ? '{\"a\":4, default:5} : b;",
                           '    $display("%0d %0d %0d", a["a"], a["z"], a.size());', "    c = 0;",
                           "    a = c ? '{\"a\":4, default:6} : b;",
                           '    $display("%0d %0d %0d", a["b"], a["z"], a.size());', "  end",
                           "endmodule"],
           ["4 5 1", "1 5 1"], "7.9.11 10.8 11.4.11")
    yield ("keys", ["class item; endclass", "typedef struct { int a; string b; } key_t;",
                    "module top;", "  int by_item[item];", "  int by_record[key_t];", "  item one, two;",
                    "  int by_int[int];", "  initial begin", "    one = new; two = new;",
                    "    by_item = '{default:1};", "    by_item[one] += 1;",
                    '    $display("%0d %0d %0d", by_item[one], by_item[two], by_item.size());',
                    "    by_record = '{'{2, \"x\"}:3, default:4};",
                    '    $display("%0d %0d", by_record[\'{2, "x"}], by_record[\'{2, "y"}]);',
                    "    // A pattern without items clears the array.", "    by_int = '{5:6};",
                    "    by_int = '{default:0};", '    $display("%0d", by_int.size());', "  end",
                    "endmodule"],
           ["2 1 1", "3 4", "0"], "7.8.3 7.8.4 7.9.11")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    wanted = files()
    stale = [n for n, t in wanted.items()
             if not (OUT / n).exists() or (OUT / n).read_text() != t]
    extra = [p for p in OUT.glob(PREFIX + "*") if p.name not in wanted]
    if args.check:
        for name in [*stale, *(p.name for p in extra)]:
            print(f"out of date: {name}", file=sys.stderr)
        return 1 if stale or extra else 0
    for name in stale:
        (OUT / name).write_text(wanted[name])
    for path in extra:
        path.unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
