#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of %p of associative arrays (docs/notes/uvm-library-forms-proposal.md,
B4; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_associative_pattern_matrix.py           # writes the files
  tools/gen_associative_pattern_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 21.2.1.6; SYSTEM_TASKS.md 3.9): an associative array prints as
'{key:value, ...} in the order of its keys, whatever the order of the writes was; the key and the
value print as they would alone, so %0p gives the positional form of a structure in either; an
empty array is '{}. The spaces of %p are the implementation's, so
tests/cli/run_struct_container_pattern_tests.py compares tokens.

The axes: the key type x the place (a module variable, an automatic variable, a class property
through a handle, a class property inside a method), and in every design each element type. Each
array is printed empty, then with %p, %0p and through $sformatf. One more design for each key type
prints an array with $monitor: once at first, then after each step that adds, changes or removes an
entry, and not after a write of the same value. The designs and expected.json are written to
tests/cli/associative_pattern/.
"""

import argparse
import itertools
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "cli" / "associative_pattern"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it whenever they change.
VERSION = 1

TYPES = ["typedef enum bit [1:0] {RED, GREEN, BLUE} colour_t;",
         "typedef struct packed { bit [3:0] hi, lo; } pair_t;",
         "typedef struct { int n; string s; } rec_t;",
         "typedef int list_t[$];", "typedef int table_t[string];", "class item; endclass"]
# name: (the index type, two keys in their order as (source, named form, positional form))
KEYS = {
    "int": ("int", [("-3", "-3", "-3"), ("10", "10", "10")]),
    "string": ("string", [('"a"', '"a"', '"a"'), ('"b c"', '"b c"', '"b c"')]),
    "vector": ("bit [7:0]", [("8'd5", "5", "5"), ("8'd200", "200", "200")]),
    "four_state": ("logic [3:0]", [("4'd1", "1", "1"), ("4'd9", "9", "9")]),
    "enum": ("colour_t", [("GREEN", "GREEN", "GREEN"), ("BLUE", "BLUE", "BLUE")]),
    "packed": ("pair_t", [("8'h12", "'{hi:1, lo:2}", "'{1, 2}"),
                          ("8'h31", "'{hi:3, lo:1}", "'{3, 1}")]),
    "record": ("rec_t", [("rec_t'{1, \"b\"}", "'{n:1, s:\"b\"}", "'{1, \"b\"}"),
                         ("rec_t'{2, \"a\"}", "'{n:2, s:\"a\"}", "'{2, \"a\"}")]),
}
# name: (the element type, two values as (source, named form, positional form))
ELEMENTS = {
    "int": ("int", [("7", "7", "7"), ("-1", "-1", "-1")]),
    "unknown": ("logic [3:0]", [("4'bx", "x", "x"), ("4'd9", "9", "9")]),
    "string": ("string", [('"x"', '"x"', '"x"'), ('""', '""', '""')]),
    "enum": ("colour_t", [("BLUE", "BLUE", "BLUE"), ("RED", "RED", "RED")]),
    "handle": ("item", [("it", "item@1", "item@1"), ("null", "null", "null")]),
    "packed": ("pair_t", [("8'h45", "'{hi:4, lo:5}", "'{4, 5}"),
                          ("8'h06", "'{hi:0, lo:6}", "'{0, 6}")]),
    "queue": ("list_t", [("two", "'{1, 2}", "'{1, 2}"), ("none", "'{}", "'{}")]),
    "table": ("table_t", [("inner", "'{\"k\":4, \"m\":5}", "'{\"k\":4, \"m\":5}"),
                          ("blank", "'{}", "'{}")]),
}
PLACES = ("module", "automatic", "property", "method")
VALUES = ["item it;", "list_t two, none;", "table_t inner, blank;"]
PREPARE = ["it = new;", "two = '{1, 2};", 'inner["m"] = 5;', 'inner["k"] = 4;']


def shown(name):
    return [f'$display("%p", {name});', f'$display("%0p", {name});',
            f's = $sformatf("[%p]", {name});', '$display("%s", s);']


def source(key, place):
    index, keys = KEYS[key]
    prefix = "b." if place == "property" else ""
    declared = [f"{kind} of_{name}[{index}];" for name, (kind, _) in ELEMENTS.items()]
    steps, expected = PREPARE[:], []
    for name, (_, values) in ELEMENTS.items():
        variable = f"{prefix}of_{name}"
        steps += [f'$display("%p", {variable});',
                  # The later key first: the order printed is the keys', not the writes'.
                  *(f"{variable}[{k[0]}] = {v[0]};"
                    for k, v in reversed(list(zip(keys, values)))),
                  *shown(variable)]
        named, positional = ("'{" + ", ".join(f"{k[form]}:{v[form]}"
                                              for k, v in zip(keys, values)) + "}"
                             for form in (1, 2))
        expected += ["'{}", named, positional, f"[{named}]"]
    lines = TYPES[:]
    if place in ("property", "method"):
        body = (["  function void show();", *("    " + v for v in [*VALUES, "string s;"]),
                 *("    " + s for s in steps), "  endfunction"] if place == "method" else [])
        lines += ["class box;", *("  " + d for d in declared), *body, "endclass", "module top;"]
        if place == "method":
            lines += ["  box b = new;", "  initial b.show();"]
        else:
            lines += ["  box b = new;", *("  " + v for v in [*VALUES, "string s;"]),
                      "  initial begin", *("    " + s for s in steps), "  end"]
    elif place == "module":
        lines += ["module top;", *("  " + d for d in [*declared, *VALUES, "string s;"]),
                  "  initial begin", *("    " + s for s in steps), "  end"]
    else:
        lines += ["module top;", "  task automatic run();",
                  *("    " + d for d in [*declared, *VALUES, "string s;"]),
                  *("    " + s for s in steps), "  endtask", "  initial run();"]
    return lines + ["endmodule"], "\n".join(expected)


def monitored(key):
    index, ((first, one, _), (last, two, _)) = KEYS[key]
    steps = [("", "'{}"), (f"m[{last}] = 1;", f"'{{{two}:1}}"),
             (f"m[{first}] = 2;", f"'{{{one}:2, {two}:1}}"), (f"m[{first}] = 2;", None),
             (f"m[{first}] = 3;", f"'{{{one}:3, {two}:1}}"), (f"m.delete({last});", f"'{{{one}:3}}")]
    lines = [*TYPES, "module top;", f"  int m[{index}];", "  initial begin", '    $monitor("%p", m);',
             *(f"    #1 {step}" if step else "    #1;" for step, _ in steps), "  end", "endmodule"]
    return lines, "\n".join(text for _, text in steps if text is not None)


def files():
    out, cells = {}, {}
    for key, place in [*itertools.product(KEYS, PLACES), *((key, "monitor") for key in KEYS)]:
        name = f"{key}_{place}"
        lines, cells[name] = source(key, place) if place != "monitor" else monitored(key)
        text = [f"// {name}: %p of associative arrays (21.2.1.6; SYSTEM_TASKS 3.9).",
                "// Generated by tools/gen_associative_pattern_matrix.py; change the generator, "
                "not this file."] + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
    out["expected.json"] = json.dumps(
        {"generator": f"gen_associative_pattern_matrix.py@{VERSION}", "cells": cells},
        indent=1, sort_keys=True) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob("*")} if OUT.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                OUT.mkdir(parents=True, exist_ok=True)
                path.write_text(text)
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
