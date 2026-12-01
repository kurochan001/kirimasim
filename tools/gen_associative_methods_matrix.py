#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of associative-array keys and methods (P5.1,
docs/notes/p5-associative-arrays-proposal.md; TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_associative_methods_matrix.py           # writes the files
  tools/gen_associative_methods_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.8.1, 7.8.2, 7.8.4, 7.9.1-7.9.7, 12.7.3): an
integral key orders numerically, signed or unsigned as its type is; an
enumeration by its value; a string by unsigned byte order, a string
before a longer one that begins with it. num() and size() count the
entries; delete() removes them all and delete(index) the one entry, if
there is one; exists(index) is 1 or 0. first, last, next and prev assign
the key of the smallest entry, the largest, the first after the index
variable's value and the last before it, and return 1; when there is no
such entry they return 0 and leave the variable unchanged. foreach visits
the keys in order.

The axes: the key type (two-state and four-state, signed and unsigned,
of 8 to 100 bits; an enumeration; a string; a signed packed structure)
and the place of the array (a module variable, a local of a static task,
a local of an automatic task). Each design runs every method on an empty
array, then on five entries written in an order that is not the key
order: the smallest and largest keys, a key between two entries that is
not one, and the ends of the order. Its expected output is computed here
from the rules above, without kirimasim; these are simulation tests in
tests/suite/containers/.

kirimasim's own rule for a key with X or Z in a method (the standard sets
the result only for a read, 7.8.6): the key is absent, with the warning
of a read. exists gives 0, delete(index) does nothing, next and prev give
0 and leave the variable unchanged. One design per four-state key type
checks it in tests/cli/associative_xz/ (run_associative_xz_tests.py),
with the warning at each call.
"""

import argparse
import itertools
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "containers"
CLI = ROOT / "tests" / "cli" / "associative_xz"
PREFIX = "assoc_methods_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
WARNING = "associative array index contains X or Z"

ENUM = {"E_NEG": -3, "E_ZERO": 0, "E_FIVE": 5, "E_BIG": 100}


def integral(type_, width, signed, four, values, between):
    return {"type": type_, "width": width, "signed": signed, "four": four, "values": values,
            "between": between, "kind": "integral"}


# Each key type: its declaration, and five keys in the order they are
# written; `between` is no entry's key and lies between the second and
# third keys in order.
KEYS = {
    "bit8": integral("bit [7:0]", 8, False, False, [200, 3, 0, 255, 17], 4),
    "byte": integral("byte", 8, True, False, [5, -128, -100, 127, 0], -64),
    "int": integral("int", 32, True, False, [7, -2147483648, -5, 2147483647, 0], -3),
    "int_unsigned": integral("int unsigned", 32, False, False,
                             [4294967295, 1, 0, 2147483648, 65536], 2),
    "longint": integral("longint", 64, True, False,
                        [42, -9223372036854775808, -10, 9223372036854775807, 0], -2),
    "bit100": integral("bit [99:0]", 100, False, False,
                       [1 << 99, 5, (1 << 64) + 1, 0, (1 << 100) - 1], 1 << 63),
    "logic8": integral("logic [7:0]", 8, False, True, [0xFF, 0x00, 0x80, 0x7F, 0x01], 0x40),
    "integer": integral("integer", 32, True, True, [-10, 100, -100, 0, 2147483647], -5),
    "logic70s": integral("logic signed [69:0]", 70, True, True,
                         [-(1 << 69), (1 << 69) - 1, -(1 << 50), 0, 1 << 40], -(1 << 40)),
    "packed_struct": dict(integral("ps_t", 8, True, True, [0x12, -128, 0x7F, -50, 0], -20),
                          typedef="typedef struct packed signed { logic [3:0] hi; logic [3:0] lo; } "
                                  "ps_t;"),
    "enum": {"kind": "enum", "type": "e_t", "values": ["E_FIVE", "E_NEG", "E_BIG", "E_ZERO"],
             "between": 1, "four": False,
             "typedef": "typedef enum int {" + ", ".join(f"{n}={v}" for n, v in ENUM.items())
                        + "} e_t;"},
    "string": {"kind": "string", "type": "string", "values": ["m", "", "abc", "a", "zz"],
               "between": "a0", "four": False},
}
PLACES = ("module", "static_task", "automatic_task")


def order(key):
    """The key's sort value (7.8.4): numeric, by enumeration value, or bytes."""
    if key["kind"] == "string":
        return lambda v: v.encode()
    if key["kind"] == "enum":
        return lambda v: ENUM[v] if isinstance(v, str) else v
    return lambda v: v


def literal(key, v):
    if key["kind"] == "string":
        return f'"{v}"'
    if key["kind"] == "enum":
        return v if isinstance(v, str) else f"e_t'({v})"
    return f"{type_name(key)}'({'-' if v < 0 else ''}{key['width']}'d{abs(v)})"


def type_name(key):
    """The name the design gives the key type: k_t for a built-in integral type."""
    return "k_t" if key["kind"] == "integral" and key["type"] != "ps_t" else key["type"]


def shown(key, v):
    """What %0d (integral), .name() (enumeration) or %s (string) prints."""
    if key["kind"] == "enum":
        return v
    if key["kind"] == "string":
        return f"'{v}'"
    return str(v)


def fmt(key):
    return {"string": "'%s'", "enum": "%s"}.get(key["kind"], "%0d")


def arg(key, var):
    return f"{var}.name()" if key["kind"] == "enum" else var


def design(key_name, place):
    key = KEYS[key_name]
    sort = order(key)
    keys = sorted(key["values"], key=sort)
    elem = {v: 10 * (i + 1) for i, v in enumerate(key["values"])}
    lit = lambda v: literal(key, v)
    f, a = fmt(key), (lambda var: arg(key, var))
    body, out = [], []

    def say(text, values, expected):
        body.append(f'$display("{text}"{"".join(", " + v for v in values)});')
        out.append(expected)

    first_key, start = keys[0], key["values"][0]
    # The empty array: nothing found, the variable unchanged.
    body.append(f"k = {lit(start)};")
    say("empty num %0d size %0d", ["aa.num()", "aa.size()"], "empty num 0 size 0")
    for method in ("first", "last", "next", "prev"):
        body.append(f"r = aa.{method}(k);")
        say(f"empty {method} %0d {f}", ["r", a("k")], f"empty {method} 0 {shown(key, start)}")
    say("empty exists %0d", [f"aa.exists({lit(start)})"], "empty exists 0")
    body.append(f"aa.delete({lit(start)});")
    say("empty delete num %0d", ["aa.num()"], "empty delete num 0")
    # Five entries, written out of order.
    for v in key["values"]:
        body.append(f"aa[{lit(v)}] = {elem[v]};")
    n = len(keys)
    say("num %0d size %0d", ["aa.num()", "aa.size()"], f"num {n} size {n}")
    say("exists %0d %0d", [f"aa.exists({lit(keys[2])})", f"aa.exists({lit(key['between'])})"],
        "exists 1 0")
    body.append("r = aa.first(k);")
    say(f"first %0d {f}", ["r", a("k")], f"first 1 {shown(key, keys[0])}")
    body.append(f"for (int i = 0; i < {n + 1} && aa.next(k); i++)")
    say(f"next {f} %0d", [a("k"), "aa[k]"], None)
    out.pop()
    body[-2:] = [body[-2] + " " + body[-1]]
    out.extend(f"next {shown(key, v)} {elem[v]}" for v in keys[1:])
    body.append("r = aa.next(k);")
    say(f"after last %0d {f}", ["r", a("k")], f"after last 0 {shown(key, keys[-1])}")
    body.append("r = aa.last(k);")
    say(f"last %0d {f}", ["r", a("k")], f"last 1 {shown(key, keys[-1])}")
    body.append(f"for (int i = 0; i < {n + 1} && aa.prev(k); i++)")
    say(f"prev {f} %0d", [a("k"), "aa[k]"], None)
    out.pop()
    body[-2:] = [body[-2] + " " + body[-1]]
    out.extend(f"prev {shown(key, v)} {elem[v]}" for v in reversed(keys[:-1]))
    body.append("r = aa.prev(k);")
    say(f"before first %0d {f}", ["r", a("k")], f"before first 0 {shown(key, keys[0])}")
    between = key["between"]
    assert sort(keys[1]) < sort(between) < sort(keys[2]) and between not in keys
    body.append(f"k = {lit(between)}; r = aa.next(k);")
    say(f"next between %0d {f}", ["r", a("k")], f"next between 1 {shown(key, keys[2])}")
    body.append(f"k = {lit(between)}; r = aa.prev(k);")
    say(f"prev between %0d {f}", ["r", a("k")], f"prev between 1 {shown(key, keys[1])}")
    body.append(f"foreach (aa[j]) $display(\"each {f} %0d\", {a('j')}, aa[j]);")
    out.extend(f"each {shown(key, v)} {elem[v]}" for v in keys)
    body.append(f"aa.delete({lit(first_key)});")
    body.append(f"aa.delete({lit(between)});")
    say("delete num %0d exists %0d", ["aa.num()", f"aa.exists({lit(first_key)})"],
        f"delete num {n - 1} exists 0")
    body.append("r = aa.first(k);")
    say(f"first after delete %0d {f}", ["r", a("k")], f"first after delete 1 {shown(key, keys[1])}")
    body.append("aa.delete();")
    body.append("r = aa.last(k);")
    say(f"cleared num %0d last %0d {f}", ["aa.num()", "r", a("k")],
        f"cleared num 0 last 0 {shown(key, keys[1])}")
    return body, out


def source(key_name, place, body):
    key = KEYS[key_name]
    types = [key.get("typedef", "")] if "typedef" in key else []
    if type_name(key) == "k_t":
        types.append(f"typedef {key['type']} k_t;")
    ktype = type_name(key)
    decls = [f"int aa[{ktype}];", f"{ktype} k;", "int r;"]
    lines = ["module top;"] + [f"  {t}" for t in types]
    statements = [f"    {s}" for s in body]
    if place == "module":
        lines += [f"  {d}" for d in decls] + ["  initial begin"] + statements + ["  end"]
    else:
        lifetime = " automatic" if place == "automatic_task" else ""
        lines += [f"  task{lifetime} run();"] + [f"    {d}" for d in decls] + statements
        lines += ["  endtask", "  initial run();"]
    return lines + ["endmodule"]


def xz_design(key_name):
    """Keys with X or Z in methods (kirimasim's rule): absent, with a warning;
    next and prev leave the variable with its X and Z bits."""
    key = KEYS[key_name]
    w, name = key["width"], type_name(key)
    keys = sorted(key["values"], key=order(key))
    body = [f"aa[{literal(key, keys[0])}] = 1;", f"aa[{literal(key, keys[-1])}] = 2;"]
    out, warn = [], []
    for label, bad, bits in (("x", f"{name}'({w}'bx)", "x" * w),
                             ("z", f"{name}'({w}'bz1)", "z" * (w - 1) + "1")):
        body.append(f'$display("exists {label} %0d", aa.exists({bad}));')
        warn.append(("exists", len(body)))
        out.append(f"exists {label} 0")
        body.append(f"aa.delete({bad});")
        warn.append(("delete", len(body)))
        body.append(f'$display("delete {label} num %0d", aa.num());')
        out.append(f"delete {label} num 2")
        for method in ("next", "prev"):
            body.append(f"k = {bad}; r = aa.{method}(k);")
            warn.append((method, len(body)))
            body.append(f'$display("{method} {label} %0d %b", r, k);')
            out.append(f"{method} {label} 0 {bits}")
    return body, out, warn


def files():
    suite, cli, expected = {}, {}, {}
    for key_name, place in itertools.product(KEYS, PLACES):
        name = f"{PREFIX}{key_name}_{place}"
        body, out = design(key_name, place)
        key = KEYS[key_name]
        header = ["/*", f":name: {name}",
                  f":description: associative array keyed by {key['type']}, as a "
                  f"{place.replace('_', ' ')} variable: key order, num, size, exists, delete, "
                  "first, last, next, prev and foreach",
                  ":tags: arrays associative", ":type: simulation",
                  ":lrm: 1800-2023 7.8.1 7.8.2 7.8.4 7.9.1 7.9.2 7.9.3 7.9.4 7.9.5 7.9.6 7.9.7 "
                  "12.7.3",
                  ":oracle: spec", ":spec_check: ai",
                  f":fourstate: {'yes' if key['four'] else 'no'}", ":nondeterministic: no",
                  f":generator: gen_associative_methods_matrix.py@{VERSION}", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/",
                  "// Generated by tools/gen_associative_methods_matrix.py; change the generator, "
                  "not this file."]
        suite[f"{name}.sv"] = "\n".join(header + source(key_name, place, body)) + "\n"
        suite[f"{name}.expected"] = "\n".join(out) + "\n"
    for key_name in (k for k, v in KEYS.items() if v["four"]):
        name = f"xz_{key_name}"
        body, out, warn = xz_design(key_name)
        text = ["// A key with X or Z in a method is absent, with the warning of a read",
                "// (kirimasim's rule; tools/gen_associative_methods_matrix.py states it).",
                "// Generated by tools/gen_associative_methods_matrix.py; change the generator, "
                "not this file."] + source(key_name, "module", body)
        offset = text.index("  initial begin") + 1
        warnings = []
        for method, i in warn:
            line_no = offset + i
            line = text[line_no - 1]
            column = line.index("aa." + method) + 1
            warnings.append({"line": line_no, "column": column, "message": WARNING})
        cli[f"{name}.sv"] = "\n".join(text) + "\n"
        expected[name] = {"stdout": out, "warnings": warnings}
    cli["expected.json"] = json.dumps(
        {"generator": f"gen_associative_methods_matrix.py@{VERSION}", "cells": expected},
        indent=1, sort_keys=True) + "\n"
    return suite, cli


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    suite, cli = files()
    stale = []
    for directory, wanted, prefix in ((SUITE, suite, PREFIX), (CLI, cli, "")):
        present = {p.name for p in directory.glob(prefix + "*")} if directory.exists() else set()
        for name, text in wanted.items():
            path = directory / name
            if not path.exists() or path.read_text() != text:
                stale.append(path)
                if not args.check:
                    directory.mkdir(parents=True, exist_ok=True)
                    path.write_text(text)
        for name in sorted(present - set(wanted)):
            stale.append(directory / name)
            if not args.check:
                (directory / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
