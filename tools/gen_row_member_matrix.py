#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of structures with a fixed-size array of strings,
reals, handles or containers as a member, as the elements of containers, and
of such structures and arrays as the messages of a mailbox (IEEE 1800-2023
7.2, 7.4, 7.5, 7.8, 7.10, 15.4; SIR_SPEC.md 5.8, 7.8).

  tools/gen_row_member_matrix.py           # writes the files
  tools/gen_row_member_matrix.py --check   # exit 1 if a file differs

An element is a value of its own, whole or by its members, and so is a
message: what is written to the variable after the put does not reach it.

The axes: the type of the values, the dimensions of the array, and what holds
the structure. Each design makes every use that its holder has.
"""

import argparse
import sys
from pathlib import Path

from gen_value_row_matrix import LEAVES, SHAPES, grouped

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "row_member_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (declarations, the container, the keys: two in their order and one
# with no element)
HOLDERS = {
    "queue": (["rec_t a[$];"], "a", ["0", "1", "5"]),
    "dynamic": (["rec_t a[] = new[2];"], "a", ["0", "1", "5"]),
    "by_number": (["rec_t a[int];"], "a", ["-3", "70", "5"]),
    "by_string": (["rec_t a[string];"], "a", ['"left"', '"right"', '"none"']),
    "nested": (["rec_t a[$][$];"], "a[one]", ["0", "1", "5"]),
    "fixed": (["rec_t a[2][$];"], "a[one]", ["0", "1", "5"]),
    "property": (["class holder; rec_t a[$]; endclass", "holder o = new;"], "o.a",
                 ["0", "1", "5"]),
}
MAILBOXES = ("mailbox_row", "mailbox_record")


class Design:
    def __init__(self, leaf, shape, holder):
        self.before, self.type, self.dims, self.value, self.text, self.default, self.show = \
            LEAVES[leaf]
        self.leaf, self.shape, self.holder = leaf, shape, holder
        self.sizes, self.at = SHAPES[shape]
        self.count = len(self.at)
        self.body, self.expected = [], []

    def row(self, first):
        return [first + k for k in range(self.count)]

    def literal(self, row):
        return grouped([self.value(k) for k in row], self.shape)

    def shown(self, record):
        row, number = record
        return "".join(f" {self.default if k is None else self.text(k)}" for k in row) + \
            f" {number}"

    def print(self, what, record):
        self.body.append(f'$display("%s", show({what}));')
        self.expected.append(self.shown(record))

    def container(self):
        declared, a, (first, second, none) = HOLDERS[self.holder]
        last = self.at[-1]
        index, rest = last[last.rindex("[") + 1:-1], last[:last.rindex("[")]
        if self.holder == "nested":
            self.body.append("a.push_back('{}); a.push_back('{});")
        self.body += [f"r.rows = {self.literal(self.row(1))}; r.n = 7;", f"{a}[{first}] = r;",
                      f"r.rows{self.at[1]} = {self.value(14)}; r.n = 8;", f"{a}[{second}] = r;"]
        one = [self.row(1), 7]
        two = [[1, 14, *self.row(1)[2:]], 8]
        self.print(f"{a}[{first}]", one)
        self.print(f"{a}[{second}]", two)
        # One value and one member, at constant and at variable places.
        self.body += [f"at = {index};", f"{a}[{first}].rows{self.at[0]} = {self.value(12)};",
                      f"{a}[key({second})].rows{rest}[at] = {self.value(13)};",
                      f"{a}[{second}].n = 9;"]
        one = [[12, *one[0][1:]], 7]
        two = [[*two[0][:-1], 13], 9]
        self.print(f"{a}[key({first})]", one)
        self.print(f"{a}[{second}]", two)
        self.body.append(f'$display("%s", show1({a}[key({second})].rows{rest}[at]));')
        self.expected.append(self.text(13))
        # Copies are values of their own.
        self.body += [f"s = {a}[{first}];", f"s.rows{self.at[1]} = {self.value(11)}; s.n = 3;"]
        copy = [[one[0][0], 11, *one[0][2:]], 3]
        self.print("s", copy)
        self.print(f"{a}[{first}]", one)
        self.body.append(f"{a}[{first}].rows = {a}[{second}].rows;")
        one = [two[0], 7]
        self.print(f"{a}[{first}]", one)
        self.body += [f"r = {a}[{second}];",
                      f'$display("%0d %0d %0d", {a}[{second}] == r, {a}[{first}] == r, '
                      f"{a}[{first}].rows == r.rows);",
                      f"{a}[{first}] = '{{rows: {self.literal(self.row(3))}, n: 5}};"]
        self.expected.append("1 0 1")
        one = [self.row(3), 5]
        self.print(f"{a}[{first}]", one)
        self.print(f"{a}[{none}]", [[None] * self.count, 0])
        self.body.append(f'$display("%0d", {a}.size());')
        self.expected.append("2")
        if first == "0" and self.holder != "dynamic":
            self.body += [f"{a}.push_front(s); {a}.push_back('{{{self.literal(self.row(5))}, 6}});",
                          f"foreach ({a}[i]) $display(\"%0d%s\", i, show({a}[i]));".replace(
                              "a[one][i]", "a[one, i]", 1)]
            rows = [copy, one, two, [self.row(5), 6]]
            self.expected += [f"{k}{self.shown(r)}" for k, r in enumerate(rows)]
            self.print(f"{a}.pop_front()", copy)
            self.body += [f"s = {a}.pop_back();", f"{a} = {{{a}[1], s, {a}}};",
                          f'$display("%0d", {a}.size());']
            self.expected.append("4")
            self.print("s", rows[3])
            for k, record in enumerate((two, rows[3], one, two)):
                self.print(f"{a}[{k}]", record)
        return declared

    def mailbox(self):
        record = self.holder == "mailbox_record"
        row = ".rows" if record else ""
        shown = (lambda name: name) if record else (lambda name: f"'{{{name}, 0}}")
        first, second = [self.row(1), 7 if record else 0], [self.row(1), 8 if record else 0]
        second[0] = [1, 14, *second[0][2:]]
        self.body += [f"x{row} = {self.literal(self.row(1))};", *(["x.n = 7;"] if record else []),
                      "m.put(x);", f"x{row}{self.at[1]} = {self.value(14)};",
                      *(["x.n = 8;"] if record else []),
                      '$display("%0d %0d %0d", m.try_put(x), m.try_put(x), m.num());',
                      f"x{row}{self.at[0]} = {self.value(11)};", "m.peek(y);"]
        self.expected.append("1 0 2")
        self.print(shown("y"), first)
        self.body += [f"y{row}{self.at[0]} = {self.value(12)};", "m.get(y);"]
        self.print(shown("y"), first)
        self.body.append('$display("%0d", m.try_peek(y));')
        self.expected.append("1")
        self.print(shown("y"), second)
        self.body.append('$display("%0d %0d %0d", m.try_get(y), m.try_get(y), m.num());')
        self.expected.append("1 0 0")
        self.print(shown("y"), second)
        # A get that waits for its message.
        self.body += ["fork", "begin m.get(y); $display(\"%0t\", $time); end",
                      f"begin #3; x{row} = {self.literal(self.row(5))}; m.put(x); "
                      f"x{row} = {self.literal(self.row(9))}; end", "join"]
        self.expected.append("4")
        self.print(shown("y"), [self.row(5), 8 if record else 0])
        message = "rec_t" if record else "row_t"
        return [f"mailbox #({message}) m = new(2);", f"{message} x, y;"]

    def text_of(self):
        box = self.holder in MAILBOXES
        inside = self.mailbox() if box else self.container()
        two = self.shape == "two_by_two"
        source = [*self.before, f"typedef {self.type} leaf_t{self.dims};",
                  f"typedef leaf_t row_t{self.sizes};", "typedef struct {row_t rows; int n;} rec_t;",
                  "module top;", "int one = 1, at;"]
        if self.leaf == "interface":
            source += ["virtual port ports[16];", "for (genvar g = 0; g < 16; g++) begin : made_ports",
                       "port p();", "initial begin p.n = g; ports[g] = p; end", "end"]
        key = "string" if self.holder == "by_string" else "int"
        source += [*inside, *([] if box else ["rec_t r, s;"]),
                   f"function automatic string show1(leaf_t x); return {self.show}; endfunction",
                   "function automatic string show(rec_t x);", 'string text = "";',
                   f"foreach (x.rows[{'i, j' if two else 'i'}]) text = {{text, \" \", "
                   f"show1(x.rows{'[i][j]' if two else '[i]'})}};",
                   'return {text, $sformatf(" %0d", x.n)};', "endfunction",
                   f"function automatic {key} key({key} k); return k; endfunction",
                   "initial begin",
                   *(["foreach (pool[i]) pool[i] = new(i);"] if self.leaf == "class" else []),
                   "#1;", *self.body, "end", "endmodule"]
        return source, self.expected


def cases():
    for leaf in LEAVES:
        for holder in ("queue", *MAILBOXES):
            yield leaf, "down", holder
        yield leaf, "two_by_two", "queue"
    for holder in (*HOLDERS, *MAILBOXES):
        for leaf in ("string", "queue"):
            for shape in ("offset", "two_by_two"):
                yield leaf, shape, holder


def files():
    out = {}
    for leaf, shape, holder in dict.fromkeys(cases()):
        full = f"{PREFIX}{leaf}_{shape}_{holder}"
        body, expected = Design(leaf, shape, holder).text_of()
        head = ["/*", f":name: {full}",
                f":description: fixed-size arrays {SHAPES[shape][0]} of values of type "
                f"{LEAVES[leaf][1]}{LEAVES[leaf][2]} in structures and messages ({holder})",
                ":tags: arrays", ":type: simulation",
                ":lrm: 1800-2023 7.2 7.4 7.5 7.8 7.10 15.4", ":oracle: spec",
                ":spec_check: ai", ":fourstate: no", ":nondeterministic: no", ":issue: 412",
                f":generator: gen_row_member_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{full}.expected", ":timeout: 10", "*/",
                "// Generated by tools/gen_row_member_matrix.py; change the generator, not this "
                "file."]
        out[f"{full}.sv"] = "\n".join(head + body) + "\n"
        out[f"{full}.expected"] = "\n".join(expected) + "\n"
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
        print(f"differs from tools/gen_row_member_matrix.py: tests/suite/arrays/{name}")
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
