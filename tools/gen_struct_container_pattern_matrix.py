#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of %p of containers of structures (P5.1:
docs/notes/p5-struct-container-values-proposal.md; TEST_SUITE.md,
"Mechanism matrix").

  tools/gen_struct_container_pattern_matrix.py           # writes the files
  tools/gen_struct_container_pattern_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 21.2.1.6; SYSTEM_TASKS.md 3.9): a queue or dynamic
array prints as an assignment pattern of its elements, an unpacked
structure as a named one ('{a:1, s:"x"}), and %0p gives the positional
form; integral values in decimal, strings quoted, a class handle as
<class name>@<number> or null, an empty container as '{}. The spaces of
%p are the implementation's, so tests/cli/run_struct_container_pattern_tests.py
compares tokens.

The axes: the container (a queue, a dynamic array, an empty queue) x the
structure (flat, with a nested structure, with a class handle and a
string) x the place (a module variable, an automatic variable, a class
property through a handle, a class property inside a method). Each
design prints %p and %0p with $display and %p through $sformatf. The
designs and expected.json are written to tests/cli/struct_container_pattern/.
"""

import argparse
import itertools
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "cli" / "struct_container_pattern"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

CONTAINERS = ("queue", "dynamic", "empty")
STRUCTURES = ("flat", "nested", "handle")
PLACES = ("module", "automatic", "property", "method")

TYPES = {
    "flat": ["typedef struct { int a; logic [3:0] w; } rec_t;",
             "function automatic rec_t mk(int a, int w); rec_t r; r.a = a; r.w = w; return r; "
             "endfunction"],
    "nested": ["typedef struct { string s; byte b; } inner_t;",
               "typedef struct { int a; inner_t in; } rec_t;",
               "function automatic rec_t mk(int a, string s, byte b); rec_t r; r.a = a; "
               "r.in.s = s; r.in.b = b; return r; endfunction"],
    "handle": ["class item; endclass",
               "typedef struct { item h; string s; } rec_t;",
               "function automatic rec_t mk(item h, string s); rec_t r; r.h = h; r.s = s; "
               "return r; endfunction"],
}
# The two elements: their constructor arguments, named and positional forms.
ELEMENTS = {
    "flat": [("1, 9", "'{a:1, w:9}", "'{1, 9}"), ("3, 3", "'{a:3, w:3}", "'{3, 3}")],
    "nested": [('1, "a", 5', "'{a:1, in:'{s:\"a\", b:5}}", "'{1, '{\"a\", 5}}"),
               ('2, "b", -1', "'{a:2, in:'{s:\"b\", b:-1}}", "'{2, '{\"b\", -1}}")],
    "handle": [('it, "x"', "'{h:item@1, s:\"x\"}", "'{item@1, \"x\"}"),
               ('null, "y"', "'{h:null, s:\"y\"}", "'{null, \"y\"}")],
}


def source(container, structure, place):
    dims = "[]" if container == "dynamic" else "[$]"
    v = "b.v" if place in ("property", "method") else "v"
    fill = []
    if structure == "handle":
        fill.append("it = new;")
    if container == "queue":
        fill += [f"{v}.push_back(mk({args}));" for args, _, _ in ELEMENTS[structure]]
    elif container == "dynamic":
        fill.append(f"{v} = new[2];")
        fill += [f"{v}[{k}] = mk({args});" for k, (args, _, _) in enumerate(ELEMENTS[structure])]
    show = lambda x: [f'$display("%p", {x});', f'$display("%0p", {x});',
                      f's = $sformatf("[%p]", {x}); $display("%s", s);']
    lines = TYPES[structure][:]
    declared = "item it;" if structure == "handle" else ""
    if place in ("property", "method"):
        method = (["  function void show(); string s; " + " ".join(show("v")) + " endfunction"]
                  if place == "method" else [])
        lines += ["class box;", f"  rec_t v{dims};"] + method + ["endclass", "module top;",
                  f"  box b = new; string s; {declared}", "  initial begin",
                  "    " + " ".join(fill)]
        lines.append("    b.show();" if place == "method" else "    " + " ".join(show("b.v")))
        lines += ["  end", "endmodule"]
    elif place == "module":
        lines += ["module top;", f"  rec_t v{dims}; string s; {declared}", "  initial begin",
                  "    " + " ".join(fill), "    " + " ".join(show("v")), "  end", "endmodule"]
    else:
        lines += ["module top;", f"  {declared}",
                  f"  task automatic run(); rec_t v{dims}; string s;",
                  "    " + " ".join(fill), "    " + " ".join(show("v")), "  endtask",
                  "  initial run();", "endmodule"]
    if container == "empty":
        named = positional = "'{}"
    else:
        named = "'{" + ", ".join(n for _, n, _ in ELEMENTS[structure]) + "}"
        positional = "'{" + ", ".join(p for _, _, p in ELEMENTS[structure]) + "}"
    return lines, f"{named}\n{positional}\n[{named}]"


def files():
    out, cells = {}, {}
    for container, structure, place in itertools.product(CONTAINERS, STRUCTURES, PLACES):
        name = f"{container}_{structure}_{place}"
        lines, shown = source(container, structure, place)
        text = [f"// {name}: %p of a container of structures (SYSTEM_TASKS 3.9).",
                "// Generated by tools/gen_struct_container_pattern_matrix.py; change the "
                "generator, not this file."] + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        cells[name] = shown
    out["expected.json"] = json.dumps(
        {"generator": f"gen_struct_container_pattern_matrix.py@{VERSION}", "cells": cells},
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
