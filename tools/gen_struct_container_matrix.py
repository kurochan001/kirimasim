#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of dynamic containers of unpacked structures (P5.1:
docs/notes/p5-struct-containers-proposal.md; TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_struct_container_matrix.py           # writes the files
  tools/gen_struct_container_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.5, 7.8, 7.9, 7.10, 12.7.3): an element of a queue,
dynamic array or associative array may be an unpacked structure. A select
names one element; a member of it is read and written like a variable. A
read of a missing associative entry gives the default of every member and
creates nothing; a write through a select, even of one member, creates the
entry, with the default of every other member (7.8.7). The methods of the
container work on whole elements: size, num and exists count and find
them, delete removes them, push, insert and pop move whole elements, and
foreach visits every index or key once.

The axes: the container (queue, dynamic array, associative array indexed
by int, string and class handle, and an associative array of associative
arrays) x the place (a module variable, an automatic variable of a task,
a class property used through a handle). The structure has integral,
string and class-handle members and a nested structure. Each design runs
every operation of its container; associative arrays are walked through
sums and counts, so the output does not depend on the order of class
keys, which the standard leaves open. All are simulation tests in
tests/suite/containers/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "containers"
PREFIX = "struct_container_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

PROLOGUE = [
    "class obj; int id; function new(int i); id = i; endfunction endclass",
    "typedef struct { int a; string s; obj h; struct { byte b; bit [3:0] l; } n; } rec_t;",
]
SHOW = ("  function automatic string show(rec_t r);\n"
        "    return $sformatf(\"%0d [%s] %0d %0d %0d\", r.a, r.s, r.h == null ? -1 : r.h.id, "
        "r.n.b, r.n.l);\n"
        "  endfunction")
PLACES = ("module", "automatic", "property")

# Each container: its declaration suffix, the key variable's type (or
# None), the steps with C for the container, and the lines printed.
QUEUE = (
    "[$]", None,
    ["C.push_back('{1, \"one\", o1, '{1, 1}});",
     "C.push_back('{2, \"two\", null, '{2, 2}});",
     "C.push_front('{0, \"zero\", o2, '{0, 0}});",
     "$display(\"size %0d first %s\", C.size(), show(C[0]));",
     "C.insert(1, '{5, \"five\", o3, '{5, 5}});",
     "$display(\"inserted %s / %s\", show(C[1]), show(C[2]));",
     "C[2].a = 10; C[2].n.b = 7; C[3] = '{4, \"four\", o1, '{4, 4}};",
     "$display(\"written %s / %s\", show(C[2]), show(C[3]));",
     "r = C.pop_front(); $display(\"front %s size %0d\", show(r), C.size());",
     "r = C.pop_back(); $display(\"back %s size %0d\", show(r), C.size());",
     "C.delete(0); $display(\"deleted %s size %0d\", show(C[0]), C.size());",
     "foreach (C[i]) $display(\"each %0d %s\", i, show(C[i]));",
     "C.delete(); $display(\"cleared %0d\", C.size());"],
    ["size 3 first 0 [zero] 2 0 0", "inserted 5 [five] 3 5 5 / 1 [one] 1 1 1",
     "written 10 [one] 1 7 1 / 4 [four] 1 4 4", "front 0 [zero] 2 0 0 size 3",
     "back 4 [four] 1 4 4 size 2", "deleted 10 [one] 1 7 1 size 1", "each 0 10 [one] 1 7 1",
     "cleared 0"])
DYNARRAY = (
    "[]", None,
    ["C = new[3];",
     "$display(\"size %0d default %s\", C.size(), show(C[1]));",
     "C[0] = '{1, \"one\", o1, '{1, 1}}; C[2].s = \"two\"; C[2].h = o2;",
     "$display(\"written %s / %s\", show(C[0]), show(C[2]));",
     "r = C[0]; C[1] = r; C[1].a = 6; $display(\"copied %s / %s\", show(C[0]), show(C[1]));",
     "foreach (C[i]) $display(\"each %0d %s\", i, show(C[i]));",
     "C.delete(); $display(\"cleared %0d\", C.size());"],
    ["size 3 default 0 [] -1 0 0", "written 1 [one] 1 1 1 / 0 [two] 2 0 0",
     "copied 1 [one] 1 1 1 / 6 [one] 1 1 1", "each 0 1 [one] 1 1 1", "each 1 6 [one] 1 1 1",
     "each 2 0 [two] 2 0 0", "cleared 0"])


def associative(index, k1, k2, k3, key_type):
    steps = [
        f"C[{k1}] = '{{1, \"one\", o1, '{{1, 1}}}};",
        # A write of one member that is not the first creates the entry.
        f"C[{k2}].s = \"two\";",
        f"$display(\"num %0d written %s / %s\", C.num(), show(C[{k1}]), show(C[{k2}]));",
        f"r = C[{k3}]; $display(\"missing %s num %0d exists %0d\", show(r), C.num(), "
        f"C.exists({k3}));",
        f"$display(\"missing member %0d num %0d\", C[{k3}].n.b, C.num());",
        f"C[{k2}].a = 2; C[{k2}].n.l = 9; C[{k2}].h = o2;",
        "sum = 0; foreach (C[k]) sum += C[k].a + C[k].n.l + C[k].h.id;",
        "cnt = 0; if (C.first(key)) do cnt++; while (C.next(key));",
        f"$display(\"sum %0d walked %0d exists %0d %0d\", sum, cnt, C.exists({k1}), "
        f"C.exists({k2}));",
        f"C.delete({k1}); $display(\"deleted num %0d %s\", C.num(), show(C[{k2}]));",
        # The entry made again holds every member's default.
        f"C[{k1}].a = 7; $display(\"again %s num %0d\", show(C[{k1}]), C.num());",
        "C.delete(); $display(\"cleared %0d\", C.num());"]
    out = ["num 2 written 1 [one] 1 1 1 / 0 [two] -1 0 0", "missing 0 [] -1 0 0 num 2 exists 0",
           "missing member 0 num 2", "sum 16 walked 2 exists 1 1", "deleted num 1 2 [two] 2 0 9",
           "again 7 [] -1 0 0 num 2", "cleared 0"]
    return f"[{index}]", key_type, steps, out


NESTED = (
    "[int][string]", None,
    ["C[1][\"a\"] = '{1, \"one\", o1, '{1, 1}};",
     "C[1][\"b\"].a = 2;",
     "C[2][\"a\"].s = \"x\";",
     "$display(\"num %0d %0d %0d\", C.num(), C[1].num(), C[2].num());",
     "r = C[3][\"z\"]; $display(\"missing %s num %0d\", show(r), C.num());",
     "sum = 0; foreach (C[i, j]) sum += i * 10 + C[i][j].a;",
     "$display(\"sum %0d\", sum);",
     "C[1].delete(\"a\"); $display(\"inner %0d %s\", C[1].num(), show(C[1][\"b\"]));",
     "C.delete(2); $display(\"outer %0d %0d\", C.num(), C.exists(2));"],
    ["num 2 2 1", "missing 0 [] -1 0 0 num 2", "sum 43", "inner 1 2 [] -1 0 0", "outer 1 0"])

CONTAINERS = {
    "queue": QUEUE,
    "dynarray": DYNARRAY,
    "assoc_int": associative("int", "5", "3", "9", "int"),
    "assoc_string": associative("string", "\"x\"", "\"y\"", "\"z\"", "string"),
    "assoc_class": associative("obj", "o1", "o2", "o3", "obj"),
    "nested": NESTED,
}


def source(container, place):
    suffix, key_type, steps, _ = CONTAINERS[container]
    locals_ = ["rec_t r;", "int sum, cnt;"] + ([f"{key_type} key;"] if key_type else [])
    ref = "h.c" if place == "property" else "c"
    body = [s.replace("C.", ref + ".").replace("C[", ref + "[").replace("C =", ref + " =")
            for s in steps]
    lines = list(PROLOGUE)
    if place == "property":
        lines += ["class holder;", f"  rec_t c{suffix};", "endclass"]
    lines += ["module top;", "  obj o1, o2, o3;", SHOW]
    if place == "module":
        lines += [f"  rec_t c{suffix};"] + [f"  {d}" for d in locals_]
    elif place == "property":
        lines += ["  holder h;"] + [f"  {d}" for d in locals_]
    else:
        lines += ["  task automatic run();", f"    rec_t c{suffix};"]
        lines += [f"    {d}" for d in locals_] + [f"    {s}" for s in body] + ["  endtask"]
    lines += ["  initial begin", "    o1 = new(1); o2 = new(2); o3 = new(3);"]
    if place == "automatic":
        lines += ["    run();"]
    else:
        if place == "property":
            lines += ["    h = new;"]
        lines += [f"    {s}" for s in body]
    lines += ["  end", "endmodule"]
    return lines


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}",
            ":tags: arrays struct", ":type: simulation",
            ":lrm: 1800-2023 7.2 7.5 7.8 7.9 7.10 12.7.3", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_struct_container_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_struct_container_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for container, place in itertools.product(CONTAINERS, PLACES):
        name = f"{PREFIX}{container}_{place}"
        where = {"module": "a module variable", "automatic": "an automatic variable of a task",
                 "property": "a class property"}[place]
        kind = container.replace("_", " ").replace("assoc", "associative array by")
        text = header(name, f"a {kind} of unpacked structures held as {where}") + source(
            container, place)
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(CONTAINERS[container][3]) + "\n"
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
