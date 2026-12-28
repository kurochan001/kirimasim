#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of whole structures with an array as a member in
containers that are inside fixed-size arrays (TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_container_record_matrix.py           # writes the files
  tools/gen_container_record_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.2, 7.4.5, 7.6, 7.10.1, 11.2.2, 13.5): an element of a
container is a value, whole or by its members, whatever chooses the container.

The axes: the type of the member x the container x what the container is in.
Each design makes the same uses of an element with constant indices and with
others. All are simulation tests in tests/suite/containers/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "containers"
PREFIX = "container_record_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (the type and the dimensions of the member, the indices of its values
# from the left)
MEMBERS = {
    "ints": ("int", "[3]", ["[0]", "[1]", "[2]"]),
    "vectors": ("logic [7:0]", "[4:2]", ["[4]", "[3]", "[2]"]),
    "rows": ("int", "[2][1:0]", ["[0][1]", "[0][0]", "[1][1]", "[1][0]"]),
}
# name: (the dimension, a statement that makes the elements, two keys)
CONTAINERS = {
    "queue": ("[$]", "", ("0", "1")),
    "dynamic": ("[]", "L = new[2];", ("0", "1")),
    "by_number": ("[int]", "", ("-4", "9")),
    "by_string": ("[string]", "", ('"p"', '"q"')),
    "nested": ("[$][$]", "L.push_back('{}); L.push_back('{});", ("1][0", "1][1")),
}
# name: (the declarations of `all`, the container with constant indices, and
# with others)
PLACES = {
    "array": ("list_t all[2];", "all[1]", "all[one]"),
    "dimensions": ("list_t all[1:0][3:2];", "all[0][3]", "all[1 - one][one + 2]"),
    "structures": ("struct {int k; list_t c;} all[2];", "all[1].c", "all[one].c"),
    "member": ("struct {list_t c[2]; int k;} all;", "all.c[1]", "all.c[one]"),
    "property": ("class holder; list_t all[2]; endclass holder h = new;", "h.all[1]",
                 "h.all[one]"),
    "variable": ("list_t all;", "all", "all"),
}


def design(member, container, place):
    kind, dims, at = MEMBERS[member]
    dimension, made, keys = CONTAINERS[container]
    declared, constant, other = PLACES[place]
    count = len(at)
    pattern = lambda v: ("'{'{%s, %s}, '{%s, %s}}" if member == "rows" else
                         "'{" + ", ".join(["%s"] * count) + "}") % tuple(v)
    body, expected = [], []

    def show(what, values, n):
        body.append(f'$display("%s", shown({what}));')
        expected.append("".join(f" {v}" for v in values) + f" {n}")

    if made:
        body.append(made.replace("L", constant))
    rows = {}
    for k, key in enumerate(keys):
        rows[k] = [[10 * k + v + 1 for v in range(count)], k + 5]
        value = f"'{{{pattern(rows[k][0])}, {rows[k][1]}}}"
        body.append(f"{constant}.push_back({value});" if container == "queue" else
                    f"{constant}[1].push_back({value});" if container == "nested" else
                    f"{constant}[{key}] = {value};")
    for path in (constant, other):
        first, second = (f"{path}[{key}]" for key in keys)
        body.append(f"r = {first};")
        show("r", *rows[0])
        show(second, *rows[1])
        body += [f'$display("%0d %0d", {first} == r, {second} == r);',
                 f'$display("%0d", {first}.x{at[1]});',
                 f"x = {second}.x; r.x = x; {first} = r;"]
        expected += ["1 0", str(rows[0][0][1])]
        rows[0][0] = list(rows[1][0])
        show(first, *rows[0])
        body += [f"x{at[0]} = 77; {second}.x = x; {second}.n = 8;", f"given({first});"]
        rows[1] = [[77, *rows[1][0][1:]], 8]
        rows[0] = [[3 + v for v in range(count)], 2]
        show(second, *rows[1])
        show(first, *rows[0])
        body += [f"r = one == 1 ? {second} : {first};"]
        show("r", *rows[1])
    loop, item = ("i, j", "v.x[i][j]") if member == "rows" else ("i", "v.x[i]")
    source = [f"typedef struct {{{kind} x{dims}; int n;}} rec_t;",
              f"typedef rec_t list_t{dimension};", "module top;", "int one = 1;",
              *declared.replace("endclass ", "endclass\n").split("\n"), "rec_t r;",
              f"{kind} x{dims};",
              "function automatic string shown(rec_t v);",
              f'shown = ""; foreach (v.x[{loop}]) shown = {{shown, $sformatf(" %0d", {item})}};',
              'shown = {shown, $sformatf(" %0d", v.n)};', "endfunction",
              "function automatic void given(output rec_t v);",
              f"v = '{{{pattern([3 + v for v in range(count)])}, 2}};", "endfunction",
              "initial begin", *body, "end", "endmodule"]
    return source, expected


def files():
    out = {}
    for member, container, place in itertools.product(MEMBERS, CONTAINERS, PLACES):
        name = f"{PREFIX}{member}_{container}_{place}"
        body, expected = design(member, container, place)
        header = [
            "/*", f":name: {name}",
            f":description: Structures with {MEMBERS[member][0]} x{MEMBERS[member][1]} in a "
            f"container ({container}) in what is chosen at run time ({place})",
            ":tags: containers", ":type: simulation",
            ":lrm: 1800-2023 7.2 7.4.5 7.6 7.10.1 11.2.2 13.5", ":oracle: spec",
            ":spec_check: ai", f":fourstate: {'yes' if member == 'vectors' else 'no'}",
            ":nondeterministic: no", ":issue: #456",
            f":generator: gen_container_record_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_container_record_matrix.py; change the generator, not this "
            "file."]
        out[f"{name}.sv"] = "\n".join(header + body) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    made = files()
    old = {p.name for p in OUT.glob(PREFIX + "*")}
    if args.check:
        bad = sorted(old ^ made.keys())
        bad += [n for n in made.keys() & old if (OUT / n).read_text() != made[n]]
        for name in bad:
            print(f"differs: {name}")
        return 1 if bad else 0
    for name in old - made.keys():
        (OUT / name).unlink()
    for name, text in made.items():
        (OUT / name).write_text(text)
    print(f"wrote {len(made)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
