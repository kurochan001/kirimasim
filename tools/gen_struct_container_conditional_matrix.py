#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the conditional operator on containers of
structures with members that are arrays (1800-2023 11.4.11, 7.2.2, 7.10,
Table 7-1; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_struct_container_conditional_matrix.py           # writes the files
  tools/gen_struct_container_conditional_matrix.py --check   # exit 1 if a file differs

The rules (11.4.11): with a true condition the result is the first value,
with a false one the second; with an X or Z condition both are evaluated. Two
queues or dynamic arrays of one size then give, element by element, the
element if both are equal (11.4.5) and the default of the element type if they
are not (Table 7-1, with the declared defaults of 7.2.2), and two of different
sizes give an empty one. Two associative arrays give either if they are equal
and an empty one if not.

The axes: the structure (the array after, before and between other members,
alone, of two dimensions, four-state, wide, of single bits, with declared
defaults, in a nested structure, a queue with a bound) x the container (a
queue, a bounded queue, a dynamic array, an associative array, a queue of
queues). All are simulation tests in tests/suite/containers/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "containers"
PREFIX = "array_member_conditional_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# Each structure: its members, three values as patterns, what is printed of
# one (a format and its arguments, V the element) with the texts for the three
# values and the default. The third value has an unknown bit where it can.
STRUCTS = {
    "after": ("int a; int d[2];", ("'{1, '{2, 3}}", "'{1, '{2, 4}}", "'{5, '{6, 7}}"),
              '"%0d:%0d:%0d", V.a, V.d[0], V.d[1]', ("1:2:3", "1:2:4", "5:6:7", "0:0:0")),
    "before": ("int d[2]; int a;", ("'{'{2, 3}, 1}", "'{'{4, 3}, 1}", "'{'{6, 7}, 5}"),
               '"%0d:%0d:%0d", V.d[0], V.d[1], V.a', ("2:3:1", "4:3:1", "6:7:5", "0:0:0")),
    "between": ("string s; byte d[1:3]; shortint a;",
                ("'{\"p\", '{1, 2, 3}, 4}", "'{\"q\", '{1, 2, 3}, 4}", "'{\"r\", '{5, 6, 7}, 8}"),
                '"%s:%0d:%0d:%0d:%0d", V.s, V.d[1], V.d[2], V.d[3], V.a',
                ("p:1:2:3:4", "q:1:2:3:4", "r:5:6:7:8", ":0:0:0:0")),
    "alone": ("byte d[3];", ("'{'{1, 2, 3}}", "'{'{1, 2, 4}}", "'{'{5, 6, 7}}"),
              '"%0d:%0d:%0d", V.d[0], V.d[1], V.d[2]', ("1:2:3", "1:2:4", "5:6:7", "0:0:0")),
    "two_dimensions": ("int a; byte d[2][2];",
                       ("'{1, '{'{2, 3}, '{4, 5}}}", "'{1, '{'{2, 9}, '{4, 5}}}",
                        "'{6, '{'{7, 8}, '{9, 1}}}"),
                       '"%0d:%0d:%0d:%0d:%0d", V.a, V.d[0][0], V.d[0][1], V.d[1][0], V.d[1][1]',
                       ("1:2:3:4:5", "1:2:9:4:5", "6:7:8:9:1", "0:0:0:0:0")),
    "four_state": ("logic [3:0] l[2]; bit b;",
                   ("'{'{4'h1, 4'h2}, 1}", "'{'{4'h1, 4'h2}, 0}", "'{'{4'h3, 4'b1x00}, 1}"),
                   '"%b:%b:%b", V.l[0], V.l[1], V.b',
                   ("0001:0010:1", "0001:0010:0", "0011:1x00:1", "xxxx:xxxx:0")),
    "wide": ("logic [69:0] w[2]; string s;",
             ("'{'{70'h1, 70'h2_0000_0000_0000_0003}, \"p\"}",
              "'{'{70'h1, 70'h1_0000_0000_0000_0003}, \"p\"}", "'{'{70'h4, 70'h5}, \"r\"}"),
             '"%h:%h:%s", V.w[0], V.w[1], V.s',
             (f"{1:018x}:{(2 << 64) + 3:018x}:p", f"{1:018x}:{(1 << 64) + 3:018x}:p",
              f"{4:018x}:{5:018x}:r", f"{'x' * 18}:{'x' * 18}:")),
    "bits": ("bit f[3]; int a;", ("'{'{1, 0, 1}, 2}", "'{'{1, 1, 1}, 2}", "'{'{0, 0, 1}, 3}"),
             '"%b%b%b:%0d", V.f[0], V.f[1], V.f[2], V.a', ("101:2", "111:2", "001:3", "000:0")),
    "defaults": ("int a = 4; int d[2] = '{5, 6};",
                 ("'{1, '{2, 3}}", "'{1, '{2, 4}}", "'{5, '{6, 7}}"),
                 '"%0d:%0d:%0d", V.a, V.d[0], V.d[1]', ("1:2:3", "1:2:4", "5:6:7", "4:5:6")),
    "nested": ("string s; struct { bit [6:0] m[2]; int z; } in;",
               ("'{\"p\", '{'{1, 2}, 3}}", "'{\"p\", '{'{1, 4}, 3}}", "'{\"r\", '{'{5, 6}, 7}}"),
               '"%s:%0d:%0d:%0d", V.s, V.in.m[0], V.in.m[1], V.in.z',
               ("p:1:2:3", "p:1:4:3", "r:5:6:7", ":0:0:0")),
    "bounded_member": ("int a; int d[$:2];", ("'{1, '{2, 3}}", "'{1, '{2, 3, 4}}", "'{5, '{6}}"),
                       '"%0d:%0d:%p", V.a, V.d.size(), V.d',
                       ("1:2:'{2, 3}", "1:3:'{2, 3, 4}", "5:1:'{6}", "0:0:'{}")),
}
CONTAINERS = {"queue": "[$]", "bounded": "[$:3]", "dynamic": "[]", "assoc": "[int]",
              "nested": "[$][$]"}
WORDS = {"queue": "queues", "bounded": "bounded queues", "dynamic": "dynamic arrays",
         "assoc": "associative arrays", "nested": "queues of queues"}
DEFAULT = 3


def literal(c, rows):
    """The pattern of a value: rows of the numbers of its elements."""
    if c == "nested":
        return "'{" + ", ".join("'{" + ", ".join(f"v{n}" for n in row) + "}" for row in rows) + "}"
    flat = [n for row in rows for n in row]
    if c == "assoc":
        return "'{" + ", ".join(f"{k}: v{n}" for k, n in enumerate(flat)) + "}"
    return "'{" + ", ".join(f"v{n}" for n in flat) + "}"


def combined(c, unknown, left, right):
    """What an unknown condition gives (11.4.11). An element with an unknown
    bit, whose number is in `unknown`, equals none."""
    def same(a, b):
        return a == b and not any(n in unknown for n in a)

    if c == "assoc":
        return left if same([n for r in left for n in r], [n for r in right for n in r]) else []
    if len(left) != len(right):
        return []
    # The default of an element that is a queue is an empty queue.
    default = [] if c == "nested" else [DEFAULT]
    return [a if same(a, b) else default for a, b in zip(left, right)]


def source(kind, c):
    members, values, form, texts = STRUCTS[kind]
    unknown = {k for k, text in enumerate(texts[:3]) if "x" in text}
    dims = CONTAINERS[c]
    element = "v[i][k]" if c == "nested" else "v[i]"
    text, arguments = form.split('", ', 1)
    size = "v.num()" if c == "assoc" else "v.size()"
    show = (f'foreach ({"v[i, k]" if c == "nested" else "v[i]"}) r = {{r, $sformatf(" %0d={text[1:]}"'
            f', i, {arguments.replace("V", element)})}};')
    lines = ["module top;", f"  typedef struct {{ {members} }} item_t;",
             f"  typedef item_t list_t{dims};", "  function automatic void show(list_t v);",
             f'    string r = $sformatf("%0d", {size});', f"    {show}", "    $display(\"%s\", r);",
             "  endfunction", *(f"  item_t v{k} = {value};" for k, value in enumerate(values)),
             "  list_t p, q, r;", "  logic c;", "  initial begin"]
    expected = []

    def shown(rows):
        out = str(len([n for row in rows for n in row]) if c == "assoc" else len(rows))
        flat = [(k, n) for k, row in enumerate(rows) for n in row]
        if c == "assoc":
            flat = list(enumerate(n for _, n in flat))
        return out + "".join(f" {k}={texts[n]}" for k, n in flat)

    pairs = [([[0], [1]], [[0], [2]]), ([[1], [0], [2]], [[1], [0], [2]]), ([[0]], [[0], [1]]),
             ([], [])]
    if c == "nested":
        pairs[0] = ([[0, 1], [2]], [[0, 1], [0]])
    for left, right in pairs:
        for name, rows in (("p", left), ("q", right)):
            lines.append(f"    {name} = {literal(c, rows)};" if rows else f"    {name}.delete();")
        for condition, value in (("1'b1", left), ("1'b0", right),
                                 ("1'bx", combined(c, unknown, left, right)),
                                 ("1'bz", combined(c, unknown, right, left))):
            sides = "q : p" if condition == "1'bz" else "p : q"
            lines.append(f"    c = {condition}; r = c ? {sides}; show(r);")
            expected.append(shown(value))
    lines += ["  end", "endmodule"]
    return lines, expected


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}",
            ":tags: containers struct conditional", ":type: simulation",
            ":lrm: 1800-2023 7.2.2 7.10 11.4.5 11.4.11", ":issue: #443", ":oracle: spec",
            ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
            f":generator: gen_struct_container_conditional_matrix.py@{VERSION}",
            ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_struct_container_conditional_matrix.py; change the "
            "generator, not this file."]


def files():
    out = {}
    for kind, c in itertools.product(STRUCTS, CONTAINERS):
        name = f"{PREFIX}{kind}_{c}"
        lines, expected = source(kind, c)
        text = header(name, f"The conditional operator on {WORDS[c]} of a structure with a "
                      + ("queue member with a bound" if kind == "bounded_member"
                         else "fixed-size array member")) + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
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
