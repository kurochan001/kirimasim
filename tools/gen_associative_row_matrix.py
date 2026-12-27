#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of associative arrays whose elements are fixed-size
arrays (IEEE 1800-2023 7.4.5, 7.8, 7.9, 10.9.1, 12.7.3; SIR_SPEC.md 5.8).

  tools/gen_associative_row_matrix.py           # writes the files
  tools/gen_associative_row_matrix.py --check   # exit 1 if a file differs

An entry is a fixed-size array of its own: it is read, written, copied and
compared as a whole and by its elements. A write to one element of a missing
entry makes the entry with the default value first (7.8.7), and a read of a
missing entry gives the default without making it (7.8.6, 7.9.11). An index out
of the bounds of the fixed-size array reads the default of the element and
writes nothing (7.4.5).

The axes: the type of the element, the bounds, the type of the key, and the
place of the variable. Each design does all operations; the expected values come
from a model of the array in this file.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "containers"
PREFIX = "associative_row_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (the type, its width, whether it is signed, whether it has four states)
TYPES = {
    "bit": ("bit", 1, False, False),
    "byte": ("byte", 8, True, False),
    "int": ("int", 32, True, False),
    "logic": ("logic [7:0]", 8, False, True),
    "signed5": ("logic signed [4:0]", 5, True, True),
    "longint": ("longint", 64, True, False),
    "wide": ("logic signed [98:0]", 99, True, True),
}
BOUNDS = {"size": ("[3]", (0, 1, 2)), "up": ("[2:4]", (2, 3, 4)),
          "down": ("[7:5]", (7, 6, 5)), "negative": ("[-1:1]", (-1, 0, 1))}
# name: (the key type, three keys in their order, how %p and a loop show them)
KEYS = {
    "int": ("int", ("-3", "4", "900"), "%0d", ("-3", "4", "900")),
    "string": ("string", ('""', '"b c"', '"d"'), '%s', ('""', '"b c"', '"d"')),
    "byte": ("byte unsigned", ("0", "127", "255"), "%0d", ("0", "127", "255")),
    "enum": ("color_t", ("RED", "GREEN", "BLUE"), "%s", ("RED", "GREEN", "BLUE")),
    "wildcard": ("*", ("1", "20", "300"), "%0d", ("1", "20", "300")),
    "wide": ("bit [70:0]", ("71'd0", "71'd9", "71'h40_0000_0000_0000_0000"), "%0d",
             ("0", "9", str(0x40_0000_0000_0000_0000))),
}
# name: (what stands in the module before the process, the name of the variable)
PLACES = {
    "module": ("entries_t a;", "a"),
    "property": ("class holder;\n  entries_t a;\nendclass\nholder o = new;", "o.a"),
    "static_property": ("class holder;\n  static entries_t a;\nendclass", "holder::a"),
    "member": ("struct {\n  int n;\n  entries_t a;\n} s;", "s.a"),
    "instance": ("holder h();", "h.a"),
    "package": ("", "types::a"),
    "automatic": ("", "a"),
    "row": ("entries_t a[2];", "a[1]"),
    "nested": ("entries_t a[string];", 'a["n"]'),
}


def design(kind, bounds, key, place):
    text, width, signed, fourstate = TYPES[kind]
    dimension, at = BOUNDS[bounds]
    key_type, keys, key_format, shown = KEYS[key]
    before, a = PLACES[place]
    none = "x" if fourstate else 0

    def fit(value):
        if value == "x":
            return value
        value &= (1 << width) - 1
        return value - (1 << width) if signed and value >> (width - 1) else value

    def entry(values):
        return "'{" + ", ".join(str(v) if v == "x" else f"{v}" for v in values) + "}"

    def whole(array):
        return "'{" + ", ".join(f"{shown[k]}:{entry(array[k])}" for k in sorted(array)) + "}"

    lines, expected, warned = [], [], []
    now, default = {}, [none] * 3

    def show(form, *values, text=None):
        lines.append(f'$display("{form}", {", ".join(values)});')
        expected.append(text)

    def warns(form, column_of, *values, text=None):
        show(form, *values, text=text)
        warned.append((len(lines) - 1, column_of))

    # Whole entries and their elements.
    now[1] = [fit(v) for v in (3, -2, 5)]
    lines.append(f"{a}[{keys[1]}] = '{{3, -2, 5}};")
    show("%p %0d", a, f"{a}.num()", text=f"{whole(now)} 1")
    now[0] = [none, fit(9), none]
    lines.append(f"{a}[{keys[0]}][{at[1]}] = 9;")
    show("%p %0d", a, f"{a}.size()", text=f"{whole(now)} 2")
    show("%0d %0d", f"{a}[{keys[1]}][{at[0]}]", f"{a}[{keys[1]}][{at[2]}]",
         text=f"{now[1][0]} {now[1][2]}")
    # A missing entry, and an index out of bounds that is known at run time.
    warns("%0d", f"{a}[{keys[2]}]", f"{a}[{keys[2]}][{at[1]}]", text=str(none))
    lines.append(f"i = {max(at) + 1};")
    show("%0d %0d", f"{a}[{keys[1]}][i]", f"{a}.exists({keys[2]})", text=f"{none} 0")
    lines.append(f"{a}[{keys[1]}][i] = 1;")
    show("%p", f"{a}[{keys[1]}]", text=entry(now[1]))
    # Operators read and write one element.
    lines.append(f"i = {at[2]}; {a}[{keys[1]}][i] += 3; {a}[{keys[1]}][{at[0]}]++;")
    now[1] = [fit(now[1][0] + 1), now[1][1], fit(now[1][2] + 3)]
    lowest = f"{a}[{keys[1]}][{at[1]}]" + ("" if width == 1 else "[0]")
    lines.append(f"{lowest} = 1;")
    now[1][1] = fit(now[1][1] | 1)
    show("%p %b", f"{a}[{keys[1]}]", lowest, text=f"{entry(now[1])} 1")
    # Entries go to variables, functions and back.
    lines.append(f"r = {a}[{keys[1]}]; r[{at[0]}] = 1; {a}[{keys[2]}] = r;")
    now[2] = [fit(1), *now[1][1:]]
    show("%p", a, text=whole(now))
    show("%0d %0d", f"{a}[{keys[1]}] == {a}[{keys[2]}]", f"{a}[{keys[2]}] === r",
         text=f"{int(now[1] == now[2])} 1")
    lines.append(f"{a}[{keys[2]}] = turned({a}[{keys[1]}]);")
    now[2] = now[1][::-1]
    lines.append(f"clear({a}[{keys[2]}]); set({a}[{keys[2]}][{at[1]}]);")
    now[2] = [fit(0), fit(1), now[2][2]]
    show("%p", f"{a}[{keys[2]}]", text=entry(now[2]))
    # The array as a whole.
    lines.append(f"b = {a}; b[{keys[1]}][{at[1]}] = 0;")
    show("%0d %0d %0d", f"b === {a}", f"b.num()", f"{a}[{keys[1]}][{at[1]}] != 0", text="0 3 1")
    walked = [f"{shown[k].strip(chr(34))}/{i}/{v}" for k in sorted(now) for i, v in zip(at, now[k])]
    loop = 'seen = {seen, $sformatf(" ' + key_format + '/%0d/%0d", LAST)};'
    last = "k.name()" if key == "enum" else "k"
    if key != "wildcard":  # 7.8.1
        lines.append('seen = "";')
        lines.append(f"foreach ({a}[k, j]) {loop.replace('LAST', f'{last}, j, {a}[k][j]')}")
        show("%s", "seen", text="".join(" " + w for w in walked))
        lines.append('seen = "";')
        lines.append(f"foreach ({a}[k]) begin")
        lines.append(f"if (k == {keys[1]}) continue;")
        lines.append(loop.replace("LAST", f"{last}, 0, {a}[k][{at[1]}]"))
        lines.append("end")
        show("%s", "seen",
             text="".join(f" {shown[k].strip(chr(34))}/0/{now[k][1]}" for k in (0, 2)))
        lines.append('seen = "";')
        lines.append(f"foreach ({a}[, j]) seen = {{seen, $sformatf(\" %0d\", j)}};")
        show("%s", "seen", text="".join(f" {i}" for i in at))
    # Streams take the elements from the left (11.4.14).
    lines.append(f"bits = {{>>{{{a}[{keys[2]}]}}}}; {{>>{{{a}[{keys[0]}]}}}} = bits;")
    now[0] = list(now[2])
    show("%p", f"{a}[{keys[0]}]", text=entry(now[0]))
    lines.append(f"{a}.delete({keys[1]});")
    del now[1]
    show("%p %0d", a, f"{a}.exists({keys[1]})", text=f"{whole(now)} 0")
    # A default of the array's own (7.9.11).
    lines.append(f"{a} = '{{{keys[2]}: '{{1, 0, 1}}, default: '{{0, 1, 0}}}};")
    now, default = {2: [fit(1), 0, fit(1)]}, [0, fit(1), 0]
    show("%p %0d", f"{a}[{keys[0]}]", f"{a}.num()", text=f"{entry(default)} 1")
    lines.append(f"{a}[{keys[1]}][{at[0]}] = 1;")
    now[1] = [fit(1), *default[1:]]
    show("%p", a, text=whole(now))

    declared = ["r_t r;", "entries_t b;", "bits_t bits;", "string seen;", "int i;"]
    head = ["package types;", "typedef enum {RED, GREEN, BLUE} color_t;",
            f"typedef {text} r_t{dimension};", f"typedef r_t entries_t[{key_type}];",
            f"typedef bit [{3 * width - 1}:0] bits_t;",
            *(["entries_t a;"] if place == "package" else []), "endpackage",
            "interface holder;", "types::entries_t a;", "endinterface"] if place in ("package", "instance") else []
    if head and place == "package":
        head = head[:-3]
    own = [] if head else ["typedef enum {RED, GREEN, BLUE} color_t;",
                           f"typedef {text} r_t{dimension};", f"typedef r_t entries_t[{key_type}];",
                           f"typedef bit [{3 * width - 1}:0] bits_t;"]
    order = ", ".join(f"x[{i}]" for i in at[::-1])
    body = [*head, "module top;", *(["import types::*;"] if head else own),
            *before.splitlines(), "function automatic r_t turned(input r_t x);",
            f"return '{{{order}}};", "endfunction", "function automatic void clear(ref r_t x);",
            f"x[{at[0]}] = 0;", "endfunction", f"function automatic void set(ref {text} x);",
            "x = 1;", "endfunction",
            "task automatic run();", *(["entries_t a;"] if place == "automatic" else []), *declared]
    offset = len(body)
    body += [*lines, "endtask", "initial run();", "endmodule"]
    return body, expected, [(offset + n, body[offset + n].index(text)) for n, text in warned]


def combinations():
    for kind in TYPES:
        yield kind, "size", "int", "module"
    for bounds in list(BOUNDS)[1:]:
        yield "logic", bounds, "string", "module"
    for key in list(KEYS)[1:]:
        yield "byte", "size", key, "module"
    for place in list(PLACES)[1:]:
        yield "int", "down", "string", place
        yield "signed5", "up", "int", place


def files():
    out = {}
    for kind, bounds, key, place in combinations():
        full = f"{PREFIX}{kind}_{bounds}_{key}_{place}"
        body, expected, warned = design(kind, bounds, key, place)
        head = ["/*", f":name: {full}",
                f":description: an associative array of fixed-size arrays: {TYPES[kind][0]} "
                f"{BOUNDS[bounds][0]}, key {KEYS[key][0]}, {place.replace('_', ' ')}",
                ":tags: containers arrays", ":type: simulation",
                ":lrm: 1800-2023 7.4.5 7.8.6 7.8.7 7.9.11 10.9.1 12.7.3", ":oracle: spec",
                ":spec_check: ai", f":fourstate: {'yes' if TYPES[kind][3] else 'no'}",
                ":nondeterministic: no", f":generator: gen_associative_row_matrix.py@{VERSION}",
                ":top_module: top", f":expected_stdout: @{full}.expected",
                f":expected_stderr: @{full}.stderr", "*/",
                "// Generated by tools/gen_associative_row_matrix.py; change the generator, not "
                "this file."]
        out[f"{full}.sv"] = "\n".join(head + body) + "\n"
        out[f"{full}.expected"] = "\n".join(expected) + "\n"
        out[f"{full}.stderr"] = "".join(
            f"{full}.sv:{len(head) + n + 1}:{column + 1}: warning: read of a nonexistent "
            "associative array entry\n" for n, column in warned)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="compare, and write nothing")
    args = parser.parse_args()
    generated = files()
    if not args.check:
        for name, text in generated.items():
            (SUITE / name).write_text(text)
        print(f"wrote {len(generated)} files")
        return 0
    known = {p.name for p in SUITE.glob(f"{PREFIX}*")}
    different = sorted(known - set(generated)) + [
        name for name, text in generated.items()
        if not (SUITE / name).exists() or (SUITE / name).read_text() != text]
    for name in different:
        print(f"differs from tools/gen_associative_row_matrix.py: tests/suite/containers/{name}")
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
