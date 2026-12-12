#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of member defaults in containers of unpacked
structures (docs/notes/struct-container-defaults-proposal.md; TEST_SUITE.md,
"Mechanism matrix").

  tools/gen_struct_container_default_matrix.py           # writes the files
  tools/gen_struct_container_default_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023; SIR_SPEC.md 4.2, 4.3; VALUE_SEMANTICS.md 3.11): a
member's declared initial value is its default (7.2.2), and a member without
one has its type's default (Table 7-1: x for four-state, 0 for two-state, 0.0
for reals, null for handles, "" for strings). An element that a container
makes without a given value has every member's default: those of new[n] and
the padding of new[n](a) (7.5.1), and an associative entry that a write
through a select or a read-modify-write makes (7.8.7). A read of an element
that does not exist gives it too: an index out of range (7.4.5), a missing
associative entry, with a warning (7.8.6), and a pop of an empty queue
(7.10.2.4, 7.10.2.5); such reads create nothing. Values that push, insert,
whole-element writes, copies and the elements that find takes (7.12.1)
carry keep theirs (7.10.2, 7.6), and new[n](a) keeps the elements it
copies (7.5.1). Under --init-values=zero,
a four-state member without a default reads 0 in the elements of new[n],
the declared defaults keep their values, and a read through an invalid
index still gives Table 7-1 (CLI.md 2.2, VALUE_SEMANTICS.md 1.4).

One structure holds every kind of member: a two-state member with a default
other than 0, a four-state member whose default has x and z bits, a
four-state member without a default, a two-state member whose default is 0
(the control, whose row records nothing), an enumeration, a nested
structure with a default of its own, a nested structure whose own
initializer overrides that default, a class handle and a string without
defaults, a string whose default is "", and, outside associative arrays,
whose elements kirimasim does not hold as reals yet, a real and a shortreal.

The axes: the container (queue, dynamic array, associative array by int
and by string, an associative array of associative arrays, an associative
array of dynamic arrays) x the operation (those of each container below)
x the place of the container (a module variable, an automatic variable of
a task, a class property used in a method, a ref formal of a function, a
ref formal of a virtual method called through its base class, an input
formal of a function), plus the --init-values=zero rows of a dynamic array
held as a module variable and as an automatic variable. All are
simulation tests in tests/suite/containers/.
"""

import argparse
import itertools
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "containers"
PREFIX = "struct_default_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# The members as the display prints them, in order: (name, format).
MEMBERS = [("b", "%0d"), ("l", "%b"), ("u", "%b"), ("z", "%0d"), ("c", "%0d"),
           ("i1.k", "%0d"), ("i1.j", "%0d"), ("i2.k", "%0d"), ("i2.j", "%0d"),
           ("h", "%0d"), ("s", "[%s]"), ("e", "[%s]")]
REALS = [("r", "%0.2f"), ("f", "%0.2f")]

# Every member's default: 7.2.2 for the declared ones, Table 7-1 for the
# others (u: x; h: null, printed as h == null; s: ""). The enumeration's
# BLUE is 2 (6.19). i1 has inner_t's own defaults; i2's initializer
# replaces them (7.2.2).
DEFAULT = {"b": "5", "l": "1x0z", "u": "xxxx", "z": "0", "c": "2", "i1.k": "7",
           "i1.j": "0", "i2.k": "9", "i2.j": "3", "h": "1", "s": "[]", "e": "[]",
           "r": "1.50", "f": "2.25"}
# A given element, written as a whole: every member has a value of its own.
GIVEN_PATTERN = ("'{b: 8'd1, l: 4'b0011, u: 4'b0110, z: 4, c: RED, i1: '{k: 2, j: 4'd1}, "
                 "i2: '{k: 3, j: 4'd2}, h: null, s: \"g\", e: \"h\"{reals}}")
GIVEN = {"b": "1", "l": "0011", "u": "0110", "z": "4", "c": "0", "i1.k": "2", "i1.j": "1",
         "i2.k": "3", "i2.j": "2", "h": "1", "s": "[g]", "e": "[h]", "r": "0.50", "f": "0.75"}


def with_(base, **changes):
    out = dict(base)
    out.update({k.replace("__", "."): v for k, v in changes.items()})
    return out


# The containers: (declaration suffix, associative).
CONTAINERS = {
    "queue": ("[$]", False),
    "dynamic": ("[]", False),
    "assoc_int": ("[int]", True),
    "assoc_string": ("[string]", True),
    "assoc_assoc": ("[int][string]", True),
    "assoc_dynamic": ("[int][]", True),
}
TITLES = {"queue": "queue", "dynamic": "dynamic array",
          "assoc_int": "associative array by int", "assoc_string": "associative array by string",
          "assoc_assoc": "associative array of associative arrays",
          "assoc_dynamic": "associative array of dynamic arrays"}
PLACE_TITLES = {"module": "a module variable", "task": "an automatic variable of a task",
                "property": "a class property", "ref_function": "a ref formal of a function",
                "ref_virtual": "a ref formal of a virtual method",
                "input_function": "an input formal of a function"}
# Two keys of an associative array, as an element select writes them.
KEYS = {"assoc_int": ("7", "9"), "assoc_string": ('"p"', '"q"'),
        "assoc_assoc": ('1]["p"', '2]["q"')}

MISSING = "warning: read of a nonexistent associative array entry"


class Op:
    """An operation: statements over C (the container), D (a second one of
    the same type), X (a structure variable) and G (the given element); the
    lines it prints; whether a missing associative read warns."""

    def __init__(self, lrm, body, expected, warns=False):
        self.lrm, self.body, self.expected, self.warns = lrm, body, expected, warns


def show(element):
    return ("SHOW", element)


def operations(container):
    """The operations of a container, by name."""
    ops = {}
    if container == "queue":
        ops["invalid_whole"] = Op("7.4.5 7.10.1", ["C.push_back(G);", "X = C[2];", show("X"),
                                                   "$display(\"%0d\", C.size());"],
                                  [DEFAULT, "1"])
        ops["invalid_member"] = Op("7.4.5 7.10.1", ["C.push_back(G);", show("C[2]"),
                                                    "$display(\"%0d\", C.size());"],
                                   [DEFAULT, "1"])
        ops["pop_front_empty"] = Op("7.10.2.4", ["X = C.pop_front();", show("X"),
                                                 "$display(\"%0d\", C.size());"],
                                    [DEFAULT, "0"])
        ops["pop_back_empty"] = Op("7.10.2.5", ["X = C.pop_back();", show("X"),
                                                "$display(\"%0d\", C.size());"],
                                   [DEFAULT, "0"])
        ops["push_control"] = Op("7.10.2.6 7.10.2.7", ["C.push_back(G);", "C.push_front(G);",
                                                       show("C[0]"), show("C[1]")],
                                 [GIVEN, GIVEN])
        ops["insert_control"] = Op("7.10.2.2", ["C.insert(0, G);", show("C[0]")], [GIVEN])
        ops["whole_write_control"] = Op("7.10.1", ["C[0] = G;", show("C[0]"),
                                                   "$display(\"%0d\", C.size());"],
                                        [GIVEN, "1"])
        ops["copy"] = Op("7.4.5 7.6", ["C.push_back(C[3]);", "C.push_back(G);", "D = C;",
                                       show("D[0]"), show("D[1]"), show("D[5]")],
                         [DEFAULT, GIVEN, DEFAULT])
        ops["find"] = Op("7.4.5 7.12.1", ["C.push_back(G);", "C.push_back(C[4]);",
                                          "D = C.find with (item.b == 5);", show("D[0]"),
                                          show("D[3]"), "$display(\"%0d\", D.size());"],
                         [DEFAULT, DEFAULT, "1"])
    elif container == "dynamic":
        ops["new_n"] = Op("7.5.1", ["C = new[2];", show("C[0]"), show("C[1]")],
                          [DEFAULT, DEFAULT])
        ops["new_grow"] = Op("7.5.1", ["C = new[1];", "C[0] = G;", "C = new[3](C);",
                                       show("C[0]"), show("C[2]")], [GIVEN, DEFAULT])
        ops["new_shrink"] = Op("7.5.1", ["C = new[3];", "C[0] = G;", "C = new[1](C);",
                                         show("C[0]"), "$display(\"%0d\", C.size());"],
                               [GIVEN, "1"])
        ops["invalid_whole"] = Op("7.4.5", ["C = new[1];", "C[0] = G;", "X = C[2];", show("X")],
                                  [DEFAULT])
        ops["invalid_member"] = Op("7.4.5", ["C = new[1];", "C[0] = G;", show("C[-1]")],
                                   [DEFAULT])
        ops["whole_write_control"] = Op("7.5.1", ["C = new[1];", "C[0] = G;", show("C[0]")],
                                        [GIVEN])
        ops["copy"] = Op("7.5.1 7.6", ["C = new[2];", "C[1] = G;", "D = C;", show("D[0]"),
                                       show("D[1]"), show("D[4]")],
                         [DEFAULT, GIVEN, DEFAULT])
        ops["find"] = Op("7.5.1 7.12.1", ["C = new[2];", "C[0] = G;",
                                          "D = C.find with (item.b == 5);", show("D[0]"),
                                          show("D[3]"), "$display(\"%0d\", D.size());"],
                         [DEFAULT, DEFAULT, "1"])
    elif container in ("assoc_int", "assoc_string", "assoc_assoc"):
        k1, k2 = KEYS[container]
        a, b = f"C[{k1}]", f"C[{k2}]"
        ops["missing_whole"] = Op("7.8.6", ["X = " + a + ";", show("X"),
                                            "$display(\"%0d\", C.num());"],
                                  [DEFAULT, "0"], warns=True)
        ops["missing_member"] = Op("7.8.6", [show(a), "$display(\"%0d\", C.num());"],
                                   [DEFAULT, "0"], warns=True)
        ops["member_write"] = Op("7.8.7", [a + ".z = 4;", show(a),
                                           "$display(\"%0d\", C.num());"],
                                 [with_(DEFAULT, z="4"), "1"])
        ops["increment"] = Op("7.8.7 11.4.2", [a + ".b++;", show(a)], [with_(DEFAULT, b="6")])
        ops["compound"] = Op("7.8.7 11.4.1", [a + ".i2.k += 10;", show(a)],
                             [with_(DEFAULT, i2__k="19")])
        ops["delete_new"] = Op("7.8.7 7.9.2", [a + " = G;", f"C.delete({k1.split(']')[0]});",
                                               a + ".z = 4;", show(a)],
                               [with_(DEFAULT, z="4")])
        ops["whole_write_control"] = Op("7.8.7", [a + " = G;", show(a)], [GIVEN])
        ops["copy"] = Op("7.8.6 7.9.9", [a + ".z = 4;", "D = C;", show("D[" + k1 + "]"),
                                         show("D[" + k2 + "]")],
                         [with_(DEFAULT, z="4"), DEFAULT], warns=True)
        if container == "assoc_assoc":
            # The outer entry exists and the inner one does not.
            ops["missing_inner"] = Op("7.8.6 7.8.7", [a + ".z = 4;", show('C[1]["q"]')],
                                      [DEFAULT], warns=True)
    else:  # assoc_dynamic
        ops["new_n"] = Op("7.5.1 7.8.7", ["C[1] = new[2];", show("C[1][1]")], [DEFAULT])
        ops["new_grow"] = Op("7.5.1", ["C[1] = new[1];", "C[1][0] = G;",
                                       "C[1] = new[2](C[1]);", show("C[1][0]"), show("C[1][1]")],
                             [GIVEN, DEFAULT])
        ops["invalid_member"] = Op("7.4.5", ["C[1] = new[1];", show("C[1][3]")], [DEFAULT])
        # A read through a missing outer entry (7.8.6, then 7.4.5 within it).
        ops["missing_member"] = Op("7.4.5 7.8.6", [show("C[2][0]"),
                                                   "$display(\"%0d\", C.num());"],
                                   [DEFAULT, "0"], warns=True)
    return ops


# The --init-values=zero rows, of a dynamic array: name -> (clauses, body,
# expected lines).
INIT_ZERO = {
    "new_n": ("7.5.1", ["C = new[2];", show("C[1]")], [with_(DEFAULT, u="0000")]),
    "invalid_member": ("7.4.5", ["C = new[1];", show("C[3]")], [DEFAULT]),
}
INIT_ZERO_PLACES = ("module", "task")

PLACES = ("module", "task", "property", "ref_function", "ref_virtual", "input_function")


def members(reals, handle):
    return [m for m in MEMBERS if handle or m[0] != "h"] + (REALS if reals else [])


def line(values, reals, handle):
    return " ".join(values[n] for n, _ in members(reals, handle))


def display(element, reals, handle):
    members_ = members(reals, handle)
    fmt = " ".join(f for _, f in members_)
    args = ", ".join(f"{element}.h == null" if n == "h" else f"{element}.{n}"
                     for n, _ in members_)
    return f'$display("{fmt}", {args});'


def statements(body, reals, handle, given):
    out = []
    for s in body:
        if isinstance(s, tuple):
            s = display(s[1], reals, handle)
        out.append(s.replace("G;", given + ";").replace("G)", given + ")"))
    return out


def declarations(reals, handle):
    lines = ["typedef enum bit [1:0] {RED, GREEN, BLUE} color_e;"]
    lines += ["class obj_c; endclass"] if handle else []
    lines += ["typedef struct { int k = 7; bit [3:0] j; } inner_t;",
             "typedef struct {",
             "  bit [7:0] b = 8'd5;",
             "  logic [3:0] l = 4'b1x0z;",
             "  logic [3:0] u;",
             "  int z = 0;",
             "  color_e c = BLUE;",
             "  inner_t i1;",
             "  inner_t i2 = '{k: 9, j: 4'd3};"]
    lines += ["  obj_c h;"] if handle else []
    lines += ["  string s;",
              "  string e = \"\";"]
    if reals:
        lines += ["  real r = 1.5;", "  shortreal f = 2.25;"]
    return lines + ["} rec_t;"]


def rename(lines, c, d, x):
    """C, D and X in the statements, as whole words."""
    names = {"C": c, "D": d, "X": x}
    return [re.sub(r"\b([CDX])\b(?=[\[\s.=;)])", lambda m: names[m.group(1)], s) for s in lines]


def source(container, place, body, reals, handle=True):
    suffix = CONTAINERS[container][0]
    given = GIVEN_PATTERN.replace("{reals}", ", r: 0.5, f: 0.75" if reals else "")
    if not handle:
        given = given.replace(" h: null,", "")
    ops = statements(body, reals, handle, given)
    lines = declarations(reals, handle)
    if place == "property":
        lines += ["class holder;", f"  rec_t c{suffix}, d{suffix};", "  function void run();",
                  "    rec_t x;"]
        lines += ["    " + s for s in rename(ops, "c", "d", "x")]
        lines += ["  endfunction", "endclass", "module top;", "  holder h;",
                  "  initial begin", "    h = new;", "    h.run();", "  end", "endmodule"]
        return lines
    if place == "ref_virtual":
        formal = f"ref rec_t c{suffix}"
        lines += ["class base;", f"  virtual function void run({formal});", "  endfunction",
                  "endclass", "class derived extends base;",
                  f"  virtual function void run({formal});", f"    rec_t d{suffix};",
                  "    rec_t x;"]
        lines += ["    " + s for s in rename(ops, "c", "d", "x")]
        lines += ["  endfunction", "endclass", "module top;", f"  rec_t m{suffix};",
                  "  base p;", "  derived v;", "  initial begin", "    v = new;", "    p = v;",
                  "    p.run(m);", "  end", "endmodule"]
        return lines
    lines += ["module top;"]
    if place == "module":
        lines += [f"  rec_t c{suffix}, d{suffix};", "  rec_t x;", "  initial begin"]
        lines += ["    " + s for s in rename(ops, "c", "d", "x")]
        lines += ["  end"]
    elif place == "task":
        lines += ["  task automatic run();", f"    rec_t c{suffix}, d{suffix};", "    rec_t x;"]
        lines += ["    " + s for s in rename(ops, "c", "d", "x")]
        lines += ["  endtask", "  initial run();"]
    else:
        direction = "ref" if place == "ref_function" else "input"
        lines += [f"  rec_t m{suffix};",
                  f"  function automatic void run({direction} rec_t c{suffix});",
                  f"    rec_t d{suffix};", "    rec_t x;"]
        lines += ["    " + s for s in rename(ops, "c", "d", "x")]
        lines += ["  endfunction", "  initial run(m);"]
    return lines + ["endmodule"]


def test(name, description, lrm, lines, expected, reals, warns, args=None, handle=True):
    header = ["/*", f":name: {name}", f":description: {description}",
              ":tags: arrays struct", ":type: simulation", f":lrm: 1800-2023 7.2.2 {lrm}",
              ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
              ":issue: 203", f":generator: gen_struct_container_default_matrix.py@{VERSION}",
              ":top_module: top"]
    if args:
        header.append(f":args: {args}")
    if warns:
        header.append(f":expected_stderr_regex: {MISSING}")
    header += [f":expected_stdout: @{name}.expected", "*/",
               "// Generated by tools/gen_struct_container_default_matrix.py; change the "
               "generator, not this file."]
    text = "\n".join(header + lines) + "\n"
    out = "\n".join(e if isinstance(e, str) else line(e, reals, handle) for e in expected) + "\n"
    return {f"{name}.sv": text, f"{name}.expected": out}


def files():
    out = {}
    for container in CONTAINERS:
        reals = not CONTAINERS[container][1]
        for (op, spec), place in itertools.product(operations(container).items(), PLACES):
            name = f"{PREFIX}{container}_{op}_{place}"
            description = (f"member defaults in a {TITLES[container]} of structures held as "
                           f"{PLACE_TITLES[place]}: {op.replace('_', ' ')}")
            out.update(test(name, description, spec.lrm,
                            source(container, place, spec.body, reals), spec.expected, reals,
                            spec.warns))
    for (op, (lrm, body, expected)), place in itertools.product(INIT_ZERO.items(),
                                                               INIT_ZERO_PLACES):
        name = f"{PREFIX}init_zero_{op}_{place}"
        description = (f"member defaults in a dynamic array of structures held as "
                       f"{PLACE_TITLES[place]} under --init-values=zero: {op.replace('_', ' ')}")
        # kirimasim does not take --init-values for a design with classes
        # yet, so this structure has no handle member.
        out.update(test(name, description, lrm + " Table 7-1",
                        source("dynamic", place, body, True, handle=False), expected, True,
                        False, "--init-values=zero", handle=False))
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
