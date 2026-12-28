#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of fixed-size arrays of strings, reals, handles and
containers as the elements of queues, dynamic and associative arrays (IEEE
1800-2023 7.4, 7.5, 7.8, 7.10, 7.12, 11.2.2, 13.5; SIR_SPEC.md 5.8).

  tools/gen_value_row_matrix.py           # writes the files
  tools/gen_value_row_matrix.py --check   # exit 1 if a file differs

Such an element is a value of its own, as one of integral values is: it is
read, written, compared, passed and copied whole or by its elements, an element
that nothing has written has the default of its type, and a write just past the
end of a queue adds one (7.10.1).

The axes: the type of the values, the dimensions of the fixed-size array, and
the container with the place that holds it. Each design makes every use that
its container has.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "value_row_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (declarations before the module, the type of a value and the dimensions
# after its name, value k, its text, the text of the default, how it prints)
LEAVES = {
    "string": ([], "string", "", lambda k: f'"s{k}"', lambda k: f"s{k}", "", "x"),
    "real": ([], "real", "", lambda k: f"{k}.5", lambda k: f"{k}.50", "0.00",
             '$sformatf("%0.2f", x)'),
    "shortreal": ([], "shortreal", "", lambda k: f"{k}.25", lambda k: f"{k}.25", "0.00",
                  '$sformatf("%0.2f", x)'),
    "class": (["class item;", "int n;", "function new(int k); n = k; endfunction", "endclass",
               "item pool[16];"],
              "item", "", lambda k: f"pool[{k}]", lambda k: f"i{k}", "null",
              'x == null ? "null" : $sformatf("i%0d", x.n)'),
    "interface": (["interface port; int n; endinterface"],
                  "virtual port", "", lambda k: f"ports[{k}]", lambda k: f"p{k}", "null",
                  'x == null ? "null" : $sformatf("p%0d", x.n)'),
    "queue": ([], "int", "[$]", lambda k: f"'{{{k}, {k + 1}}}", lambda k: f"'{{{k}, {k + 1}}}",
              "'{}", '$sformatf("%p", x)'),
    "dynamic": ([], "string", "[]", lambda k: f"'{{\"a{k}\"}}", lambda k: f"'{{\"a{k}\"}}", "'{}",
                '$sformatf("%p", x)'),
    "associative": ([], "int", "[string]", lambda k: f"'{{\"k\": {k}}}",
                    lambda k: f"'{{\"k\":{k}}}", "'{}", '$sformatf("%p", x)'),
}
# name: (the dimensions, the indices of each value from the left)
SHAPES = {
    "three": ("[3]", ["[0]", "[1]", "[2]"]),
    "down": ("[2:0]", ["[2]", "[1]", "[0]"]),
    "offset": ("[-1:1]", ["[-1]", "[0]", "[1]"]),
    "two_by_two": ("[2][1:0]", ["[0][1]", "[0][0]", "[1][1]", "[1][0]"]),
}
# name: (declarations, the container, its kind)
HOLDERS = {
    "queue": (["row_t a[$], b[$];"], "a", "queue"),
    "bounded": (["row_t a[$:9], b[$];"], "a", "queue"),
    "dynamic": (["row_t a[], b[];"], "a", "dynamic"),
    "by_number": (["row_t a[int], b[int];"], "a", "number"),
    "by_string": (["row_t a[string], b[string];"], "a", "string"),
    "nested": (["row_t a[$][$], b[$];"], "a[one]", "queue"),
    "fixed": (["row_t a[2][$], b[$];"], "a[one]", "queue"),
    "member": (["struct {int n; row_t q[$];} a;", "row_t b[$];"], "a.q", "queue"),
    "property": (["class holder;", "row_t a[$];", "endclass", "holder o = new;", "row_t b[$];"],
                 "o.a", "queue"),
    "static_property": (["class holder;", "static row_t a[];", "endclass", "row_t b[];"],
                        "holder::a", "dynamic"),
    "of_interface": (["holder h();", "row_t b[$];"], "h.a", "queue"),
    "automatic": (["row_t a[$], b[$];"], "a", "queue"),
}
KEYS = {"queue": ["0", "1", "5"], "dynamic": ["0", "1", "5"], "number": ["-3", "70", "5"],
        "string": ['"left"', '"right"', '"none"']}


def grouped(values, shape):
    """The values as an assignment pattern of the shape."""
    if shape == "two_by_two":
        return "'{" + ", ".join("'{" + ", ".join(values[k:k + 2]) + "}" for k in (0, 2)) + "}"
    return "'{" + ", ".join(values) + "}"


class Design:
    def __init__(self, leaf, shape, holder):
        self.before, self.type, self.dims, self.value, self.text, self.default, self.show = \
            LEAVES[leaf]
        self.leaf, self.shape, self.holder = leaf, shape, holder
        self.sizes, self.at = SHAPES[shape]
        self.count = len(self.at)
        self.declared, self.a, self.kind = HOLDERS[holder]
        self.keys = KEYS[self.kind]
        self.body, self.expected = [], []

    def row(self, first):
        return [first + k for k in range(self.count)]

    def literal(self, row):
        return grouped([self.value(k) for k in row], self.shape)

    def shown(self, row):
        return "".join(f" {self.default if k is None else self.text(k)}" for k in row)

    def print(self, what, row):
        self.body.append(f"$display(\"%s\", show({what}));")
        self.expected.append(self.shown(row))

    def printed(self, name, rows):
        """Every element of a container, in the order of its keys."""
        self.body.append(f'foreach ({name}[i]) $write("|%s", show({name}[i])); '
                         f'$display(" %0d", {name}.size());')
        self.expected.append("".join(f"|{self.shown(r)}" for r in rows) + f" {len(rows)}")

    def make(self):
        a, keys = self.a, self.keys
        first, second, third = self.row(1), self.row(5), self.row(9)
        if self.holder == "nested":
            self.body.append("a.push_back('{}); a.push_back('{});")
        if self.kind == "dynamic":
            self.body.append(f"{a} = new[2];")
            self.printed(a, [[None] * self.count] * 2)
        # An element written whole, just past the end of a queue.
        self.body += [f"{a}[{keys[0]}] = {self.literal(first)};", f"r = {self.literal(second)};",
                      f"{a}[{keys[1]}] = r;"]
        rows = [first, second]
        self.printed(a, rows)
        # One value, at a constant and at a variable index.
        changed = list(first)
        changed[1], changed[-1] = 14, 13
        last = self.at[-1]
        self.body += [f"{a}[{keys[0]}]{self.at[1]} = {self.value(14)};",
                      f"at = {last[last.rindex('[') + 1:-1]};",
                      f"{a}[key({keys[0]})]{last[:last.rindex('[')]}[at] = {self.value(13)};"]
        rows = [changed, second]
        self.printed(a, rows)
        self.body.append(f'$display("%s %s", show1({a}[{keys[0]}]{self.at[0]}), '
                         f"show1({a}[key({keys[1]})]{last[:last.rindex('[')]}[at]));")
        self.expected.append(f"{self.text(changed[0])} {self.text(second[-1])}")
        # A copy is a value of its own, and so is a copy of the container.
        self.body += [f"s = {a}[{keys[1]}];", f"s{self.at[0]} = {self.value(12)};"]
        copy = [12, *second[1:]]
        self.print("s", copy)
        self.print(f"{a}[{keys[1]}]", second)
        self.body += [f"b = {a};", f"b[{keys[0]}]{self.at[0]} = {self.value(11)};"]
        self.printed("b", [[11, *changed[1:]], second])
        self.print(f"{a}[{keys[0]}]", changed)
        self.body.append(f'$display("%0d %0d %0d", {a}[{keys[1]}] == r, {a}[{keys[1]}] == s, '
                         f"{a}[{keys[0]}] != b[{keys[0]}]);")
        self.expected.append("1 0 1")
        self.print(f"one == 1 ? {a}[{keys[0]}] : r", changed)
        # Arguments and results.
        self.body.append(f'$display("%s", taken({a}[{keys[0]}]));')
        self.expected.append(self.shown([15, *changed[1:]]))
        self.body += [f"given({a}[{keys[1]}]);", f"through({a}[{keys[0]}]{self.at[1]});"]
        changed = [changed[0], 15, *changed[2:]]
        rows = [changed, third]
        self.printed(a, rows)
        self.body.append(f"{a}[{keys[0]}] = made();")
        rows = [self.row(3), third]
        self.printed(a, rows)
        # An element that is not there.
        self.print(f"{a}[{keys[2]}]", [None] * self.count)
        self.body.append(f'$display("%0d %0d", {a}.size(), $size({a}[{keys[0]}]));')
        self.expected.append(f"2 {2 if self.shape == 'two_by_two' else 3}")
        if self.kind == "queue":
            self.queue(rows)
        elif self.kind == "dynamic":
            self.body.append(f"{a} = new[3]({a});")
            self.printed(a, [*rows, [None] * self.count])
        else:
            self.body.append(f"{a}.delete({keys[0]}); {a}[{keys[2]}]{self.at[0]} = "
                             f"{self.value(2)};")
            one = [2] + [None] * (self.count - 1)
            # The keys in their order: 5 before 70, and "none" before "right".
            self.printed(a, [one, rows[1]])
        return self.body, self.expected

    def queue(self, rows):
        a = self.a
        first, second = rows
        self.body += [f"{a}.push_front(r);", f"{a}.insert(1, {self.literal(self.row(2))});",
                      f"{a}.push_back(made());"]
        rows = [self.row(5), self.row(2), first, second, self.row(3)]
        self.printed(a, rows)
        self.body.append(f"s = {a}.pop_front();")
        self.print("s", rows[0])
        self.print(f"{a}.pop_back()", rows[4])
        self.body.append(f"{a} = {{{a}[1], {a}, r}};")
        rows = [first, *rows[1:4], self.row(5)]
        self.printed(a, rows)
        self.body.append(f"b = {a}.find(x) with (show(x) == show(r)); "
                         f"b = {{b, {a}.find(x, i) with (x.i == 1)}};")
        self.printed("b", [self.row(5), rows[1]])
        # Assignments between containers and fixed-size arrays of such arrays.
        self.body += [f"both = {a}[0:1]; {a} = both; {a}.delete(0);"]
        self.printed(a, [rows[1]])
        self.body += [f"both = '{{{a}[0], r}}; {a} = {{both, both}};"]
        self.printed(a, [rows[1], self.row(5)] * 2)

    def text_of(self):
        body, expected = self.make()
        types = [f"typedef {self.type} leaf_t{self.dims};", f"typedef leaf_t row_t{self.sizes};"]
        loop = "i, j" if self.shape == "two_by_two" else "i"
        item = "x[i][j]" if self.shape == "two_by_two" else "x[i]"
        source = [*self.before, *types]
        if self.holder == "of_interface":
            source += ["interface holder;", "row_t a[$];", "endinterface"]
        inside = [*self.declared, "row_t r, s, both[2];"]
        key = "string" if self.kind == "string" else "int"
        source += ["module top;", "int one = 1, at;"]
        if self.leaf == "interface":
            source += ["virtual port ports[16];", "for (genvar g = 0; g < 16; g++) begin : made_ports",
                       "port p();", "initial begin p.n = g; ports[g] = p; end", "end"]
        automatic = self.holder == "automatic"
        source += [*([] if automatic else inside),
                   f"function automatic string show1(leaf_t x); return {self.show}; endfunction",
                   "function automatic string show(row_t x);", 'string text = "";',
                   f"foreach (x[{loop}]) text = {{text, \" \", show1({item})}};", "return text;",
                   "endfunction",
                   f"function automatic {key} key({key} k); return k; endfunction",
                   "function automatic string taken(row_t x);",
                   f"x{self.at[0]} = {self.value(15)};", "return show(x);", "endfunction",
                   "function automatic void given(output row_t x);",
                   f"x = {self.literal(self.row(9))};", "endfunction",
                   "function automatic row_t made();", f"return {self.literal(self.row(3))};",
                   "endfunction", "function automatic void through(ref leaf_t x);",
                   f"x = {self.value(15)};", "endfunction", "task automatic run();",
                   *(inside if automatic else []), *body, "endtask", "initial begin",
                   *(["foreach (pool[i]) pool[i] = new(i);"] if self.leaf == "class" else []),
                   "#1;", "run();", "end", "endmodule"]
        return source, expected


def cases():
    for leaf in LEAVES:
        for shape in SHAPES:
            yield leaf, shape, "queue"
        for holder in ("dynamic", "by_string"):
            yield leaf, "down", holder
    for holder in HOLDERS:
        for leaf in ("string", "queue"):
            for shape in ("three", "two_by_two"):
                yield leaf, shape, holder


def files():
    out = {}
    for leaf, shape, holder in dict.fromkeys(cases()):
        full = f"{PREFIX}{leaf}_{shape}_{holder}"
        body, expected = Design(leaf, shape, holder).text_of()
        head = ["/*", f":name: {full}",
                f":description: fixed-size arrays {SHAPES[shape][0]} of values of type "
                f"{LEAVES[leaf][1]}{LEAVES[leaf][2]} as the elements of a container ({holder})",
                ":tags: arrays", ":type: simulation",
                ":lrm: 1800-2023 7.4 7.5 7.8 7.10 7.12 11.2.2 13.5", ":oracle: spec",
                ":spec_check: ai", ":fourstate: no", ":nondeterministic: no", ":issue: 412 454",
                f":generator: gen_value_row_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{full}.expected", ":timeout: 10", "*/",
                "// Generated by tools/gen_value_row_matrix.py; change the generator, not this "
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
        print(f"differs from tools/gen_value_row_matrix.py: tests/suite/arrays/{name}")
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
