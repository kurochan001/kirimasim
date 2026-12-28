#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of fixed-size arrays written just past the end of a
queue (IEEE 1800-2023 7.4.5, 7.10.1, 10.10, 11.4.14.3, 13.5; SIR_SPEC.md 5.8).

  tools/gen_queue_append_matrix.py           # writes the files
  tools/gen_queue_append_matrix.py --check   # exit 1 if a file differs

A write to the element after the last one adds an element, whatever its type
and however the value comes. A write behind that one or before the first one
changes nothing.

The axes: the type of the elements, and the place of the queue. Each design
makes every kind of write with every index.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "queue_append_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (the type of a value, the dimensions, the indices of the values from
# the left, value k, its text, the bits of a value or 0, how it prints)
ELEMENTS = {
    "three": ("int", "[3]", ["[0]", "[1]", "[2]"], str, str, 32, "%0d"),
    "down": ("logic [7:0]", "[2:0]", ["[2]", "[1]", "[0]"], str, str, 8, "%0d"),
    "one": ("bit [7:0]", "[1]", ["[0]"], str, str, 8, "%0d"),
    "two_by_two": ("byte", "[2][1:0]", ["[0][1]", "[0][0]", "[1][1]", "[1][0]"], str, str, 8,
                   "%0d"),
    "string": ("string", "[2]", ["[0]", "[1]"], lambda k: f'"s{k}"', lambda k: f"s{k}", 0, "%s"),
    "real": ("real", "[-1:0]", ["[-1]", "[0]"], lambda k: f"{k}.5", lambda k: f"{k}.5", 0,
             "%0.1f"),
}
# name: (declarations before the module, declarations in it, statements before
# the writes, the queue); {q} declares a queue with the name x.
PLACES = {
    "variable": ("", "{q}", "", "x"),
    "class": ("", "class holder; {q} endclass\n  holder h = new;", "", "h.x"),
    "static_property": ("", "class holder; static {q} endclass", "", "holder::x"),
    "interface": ("interface port; {q} endinterface", "port p();\n  virtual port v = p;", "",
                  "v.x"),
    "package": ("package held; {q} endpackage", "", "", "held::x"),
    "structure": ("", "struct {{ int n; {q} }} s;", "", "s.x"),
    "structures": ("", "struct {{ int n; {q} }} s[2];\n  int one = 1;", "", "s[one].x"),
    "record": ("", "struct {{ int n; {q} }} s[$];", "s.push_back('{{n: 1, x: '{{}}}});", "s[0].x"),
    "entry": ("", "typedef {t} queue_t[$]{d};\n  queue_t m[string];", 'm["k"] = \'{{}};', 'm["k"]'),
    "automatic": ("", "", "automatic {q}", "x"),
}


def value(element, first):
    """The assignment pattern whose values count from `first`, and its texts."""
    _, dims, at, literal, text, _, _ = element
    values = [literal(first + i) for i in range(len(at))]
    if dims.count("[") == 2:
        values = [f"'{{{values[0]}, {values[1]}}}", f"'{{{values[2]}, {values[3]}}}"]
    return f"'{{{', '.join(values)}}}", [text(first + i) for i in range(len(at))]


def design(element, place):
    kind, dims, at, _, _, bits, form = element
    before, inside, first, queue = PLACES[place]
    names = {"q": f"{kind} x[$]{dims};", "t": kind, "d": dims}
    lines = [line.format(**names) for line in (before,) if line]
    lines += [f"typedef {kind} row_t{dims};", "module top;"]
    if inside:
        lines.append("  " + inside.format(**names))
    lines += ["  row_t given;", "  function automatic row_t made(row_t from);",
              "    return from;", "  endfunction",
              "  task automatic fill(output row_t to, input row_t from);",
              "    #1 to = from;", "  endtask",
              "  initial begin"]
    if first:
        lines.append("    " + first.format(**names))
    held, expected, number = [], [], 0

    def show():
        lines.append(f'    $write("%0d:", {queue}.size());')
        lines.append(f'    for (int i = 0; i < {queue}.size(); i++)')
        lines.append(f'      $write(" {",".join([form] * len(at))}", ' +
                     ", ".join(f"{queue}[i]{k}" for k in at) + ");")
        lines.append("    $display;")
        expected.append(f"{len(held)}:" + "".join(" " + ",".join(row) for row in held))

    def write(index, position, way):
        nonlocal number
        number += 1
        pattern, texts = value(element, number)
        target = f"{queue}[{index}]"
        lines.append(f"    given = {pattern};")
        lines.append("    " + {
            "pattern": f"{target} = {pattern};",
            "variable": f"{target} = given;",
            "call": f"{target} = made(given);",
            "choice": f"{target} = {queue}.size() > 100 ? {queue}[0] : given;",
            "argument": f"fill({target}, given);",
            "stream": f"{{>>{{{target}}}}} = {{>>{{given}}}};",
        }[way])
        if position == len(held):
            held.append(texts)
        elif 0 <= position < len(held):
            held[position] = texts
        show()

    ways = ["pattern", "variable", "call", "choice", "argument"] + ["stream"] * bool(bits)
    for way in ways:
        write(len(held) if way == "pattern" else f"{queue}.size()", len(held), way)
        write("$+1", len(held), way)
        write("$", len(held) - 1, way)
        write(f"{queue}.size() + 1", len(held) + 1, way)
        write("-1", -1, way)
        if len(held) > 4:
            lines.append(f"    {queue} = {{}};")
            held.clear()
    # The value can be an element of the queue itself.
    write("$+1", len(held), "variable")
    lines.append(f"    {queue}[$+1] = {queue}[0];")
    held.append(held[0])
    show()
    lines += ["  end", "endmodule", ""]
    return "\n".join(lines), expected


def files():
    generated = {}
    for kind, element in ELEMENTS.items():
        for place in PLACES:
            name = f"{PREFIX}{kind}_{place}"
            source, expected = design(element, place)
            states = "yes" if element[0].startswith("logic") else "no"
            header = f"""/*
:name: {name}
:description: arrays {element[1]} of {element[0]} written just past the end of a queue ({place})
:tags: arrays
:type: simulation
:lrm: 1800-2023 7.4.5 7.10.1 10.10 11.4.14.3 13.5
:oracle: spec
:spec_check: ai
:fourstate: {states}
:nondeterministic: no
:issue: 454
:generator: gen_queue_append_matrix.py@{VERSION}
:top_module: top
:expected_stdout: @{name}.expected
:timeout: 10
*/
// Generated by tools/gen_queue_append_matrix.py; change the generator, not this file.
"""
            generated[name + ".sv"] = header + source
            generated[name + ".expected"] = "\n".join(expected) + "\n"
    return generated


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
        print(f"differs from tools/gen_queue_append_matrix.py: tests/suite/arrays/{name}")
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
