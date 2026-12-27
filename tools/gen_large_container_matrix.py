#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of queues and associative arrays with many
entries, of TEST_SUITE.md ("Mechanism matrix"), in tests/suite/containers/.

  tools/gen_large_container_matrix.py           # writes the files
  tools/gen_large_container_matrix.py --check   # exit 1 if a file differs from what it would write

An associative array goes over its indices in their order, whatever the order
in which they came (7.8, 7.9.4 to 7.9.7, 12.7.3). An entry inserted into a
queue or deleted from it moves the ones behind it (7.10.2). It is the same with
thousands of entries as with a few, and a copy is independent of its original
(7.6, 7.9.9).

The axes: the container (a queue; an associative array with an index of type
int, string or bit [69:0]); the type of the values (int, a vector of 100 bits, a
string); the order in which the entries come (rising, falling, scattered). Each
file fills the container with 9,000 entries, deletes some from its middle, puts
others there, copies it, changes the copy, and takes entries from both ends.

A line has the number of entries and a sum over all of them that depends on
their order. The expected sums come from a model below, a sorted list.
"""

import argparse
import bisect
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "containers"
PREFIX = "large_container_"
VERSION = 1
ENTRIES = 9000
MASK = 0xffffffff

# (name, the type of the index or None, an index from the number k)
CONTAINERS = [("queue", None, None), ("int", "int", "int'(k)"),
              ("string", "string", '$sformatf("%h", k)'),
              ("wide", "bit [69:0]", "{k, 38'd5}")]
# (name, the type, a value from the number n, the number of a value v)
VALUES = [("int", "int", "n * 3 - 7", "v"),
          ("vector", "logic [99:0]", "{n, 36'd9, n}", "v[99:68] ^ v[31:0] ^ (v[99:68] + 1)"),
          ("string", "string", '$sformatf("%0d", n)', "v.atoi() + 32'(v.len())")]
ORDERS = [("rising", "i * 5"), ("falling", "(40000 - i) * 5"),
          ("scattered", "32'(i * 32'd2654435761)")]


def number(order, i):
    return {"rising": i * 5, "falling": (40000 - i) * 5,
            "scattered": i * 2654435761 & MASK}[order]


def signed(k):
    return k - (1 << 32) if k >> 31 else k


def of_value(kind, n):
    if kind == "int":
        return (n * 3 - 7) & MASK
    if kind == "vector":
        return n & MASK ^ n & MASK ^ (n + 1) & MASK
    text = str(signed(n & MASK))
    return (int(text) + len(text)) & MASK


class Model:
    """The entries as pairs (what they are sorted by, the number of the value)."""

    def __init__(self, container):
        self.container = container
        self.entries = []

    def key(self, k):
        return signed(k) if self.container == "int" else k

    def put(self, k, n):
        if self.container == "queue":
            self.entries.insert(k % (len(self.entries) + 1), (0, n))
            return
        at = bisect.bisect_left(self.entries, (self.key(k), -1 << 40))
        if at < len(self.entries) and self.entries[at][0] == self.key(k):
            self.entries[at] = (self.key(k), n)
        else:
            self.entries.insert(at, (self.key(k), n))

    def remove(self, k):
        if self.container == "queue":
            del self.entries[k % len(self.entries)]
            return
        at = bisect.bisect_left(self.entries, (self.key(k), -1 << 40))
        if at < len(self.entries) and self.entries[at][0] == self.key(k):
            del self.entries[at]

    def line(self, name, values):
        total = 0
        for _, n in self.entries:
            total = (total * 31 + of_value(values, n)) & MASK
        return f"{name} {len(self.entries)} {total:08x}\n"


def program(container, values, order):
    name, index, key = container
    _, value, make, back = values
    formula = dict(ORDERS)[order]
    dims = f"[{index}]" if index else "[$]"
    put = (["    c[index(k)] = made(n);"] if index else
           ["    c.insert(int'(k % (c.size() + 1)), made(n));"])
    remove = (["    c.delete(index(k));"] if index else
              ["    c.delete(int'(k % c.size()));"])
    lines = ["module top;", f"  typedef {value} value_t;", f"  typedef value_t many_t{dims};",
             "  many_t c, d;"]
    if index:
        lines += [f"  typedef {index} index_t;",
                  "  function automatic index_t index(int unsigned k);", f"    return {key};",
                  "  endfunction"]
    lines += ["  function automatic value_t made(int n);", f"    return {make};", "  endfunction",
              "  function automatic int unsigned back(value_t v);", f"    return {back};",
              "  endfunction",
              "  function automatic int unsigned place(int i);", f"    return {formula};",
              "  endfunction",
              "  function automatic void put(ref many_t c, input int unsigned k, int n);", *put,
              "  endfunction",
              "  function automatic void remove(ref many_t c, input int unsigned k);", *remove,
              "  endfunction",
              "  function automatic void show(string name, ref many_t c);",
              "    int unsigned total = 0;",
              "    foreach (c[i]) total = total * 31 + back(c[i]);",
              '    $display("%s %0d %h", name, c.size(), total);', "  endfunction",
              "  initial begin",
              f"    for (int i = 0; i < {ENTRIES}; i++) put(c, place(i), i);",
              '    show("filled", c);', "    d = c;",
              f"    for (int i = {ENTRIES // 3}; i < {2 * ENTRIES // 3}; i++) "
              "remove(c, place(i));",
              '    show("deleted", c);',
              f"    for (int i = {ENTRIES // 2}; i < {ENTRIES}; i += 3) put(c, place(i) + 2, -i);",
              '    show("again", c);', '    show("copy", d);']
    if index:
        lines += ["    begin", "      automatic index_t at;",
                  "      automatic int unsigned total = 0;",
                  "      if (c.last(at)) do total = total * 31 + back(c[at]); while (c.prev(at));",
                  '      $display("backwards %h", total);', "      total = 0;",
                  "      for (int i = 0; i < 300; i++) begin",
                  "        at = index(place(i * 29) + 1);",
                  "        if (c.next(at)) total = total * 31 + back(c[at]);",
                  "        total += c.exists(index(place(i * 29)));", "      end",
                  '      $display("next %h", total);', "      void'(c.first(at));",
                  "      c.delete(at);", "      void'(c.last(at));", "      c.delete(at);",
                  "    end"]
    else:
        lines += ["    begin", "      automatic int unsigned total = 0;",
                  "      for (int i = 0; i < 6000; i++)",
                  "        total = total * 31 + back(i % 3 == 0 ? c.pop_back() : c.pop_front());",
                  '      $display("popped %h", total);', "    end"]
    lines += ['    show("ends", c);', "    c.delete();", '    show("empty", c);',
              "    put(c, 1, 1);", '    show("one", c);', "  end", "endmodule"]
    return lines


def expected(container, values, order):
    c = Model(container)
    for i in range(ENTRIES):
        c.put(number(order, i), i)
    out = [c.line("filled", values)]
    d = Model(container)
    d.entries = list(c.entries)
    for i in range(ENTRIES // 3, 2 * ENTRIES // 3):
        c.remove(number(order, i))
    out.append(c.line("deleted", values))
    for i in range(ENTRIES // 2, ENTRIES, 3):
        c.put((number(order, i) + 2) & MASK, -i)
    out += [c.line("again", values), d.line("copy", values)]
    if container == "queue":
        total = 0
        for i in range(6000):
            _, n = c.entries.pop(-1 if i % 3 == 0 else 0)
            total = (total * 31 + of_value(values, n)) & MASK
        out.append(f"popped {total:08x}\n")
    else:
        total = 0
        for _, n in reversed(c.entries):
            total = (total * 31 + of_value(values, n)) & MASK
        out.append(f"backwards {total:08x}\n")
        total = 0
        for i in range(300):
            k = number(order, i * 29)
            at = bisect.bisect_right(c.entries, (c.key((k + 1) & MASK), 1 << 40))
            if at < len(c.entries):
                total = (total * 31 + of_value(values, c.entries[at][1])) & MASK
            total += any(e[0] == c.key(k) for e in c.entries)
        out.append(f"next {total & MASK:08x}\n")
        c.entries = c.entries[1:-1]
    out.append(c.line("ends", values))
    c.entries = []
    out.append(c.line("empty", values))
    c.put(1, 1)
    out.append(c.line("one", values))
    return "".join(out)


def case(container, values, order):
    test = f"{PREFIX}{container[0]}_{values[0]}_{order[0]}"
    what = ("a queue" if container[1] is None else
            f"an associative array with an index of type {container[1]}")
    header = ["/*", f":name: {test}",
              f":description: {what} of 9,000 values of type {values[1]} in {order[0]} order",
              ":tags: containers " + ("queue" if container[1] is None else "assoc"),
              ":type: simulation",
              ":lrm: 1800-2023 " + ("7.6 7.10.2 12.7.3" if container[1] is None else
                                    "7.8 7.9.1 7.9.2 7.9.3 7.9.4 7.9.5 7.9.6 7.9.7 7.9.9 12.7.3"),
              ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
              f":generator: gen_large_container_matrix.py@{VERSION}", ":issue: 437",
              ":top_module: top", f":expected_stdout: @{test}.expected", "*/",
              "// Generated by tools/gen_large_container_matrix.py; change the generator, "
              "not this file."]
    yield f"{test}.sv", "\n".join(header + program(container, values, order[0])) + "\n"
    yield f"{test}.expected", expected(container[0], values[0], order[0])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    check = parser.parse_args().check
    files = dict(f for container in CONTAINERS for values in VALUES for order in ORDERS
                 for f in case(container, values, order))
    known = {p.name for p in OUT.glob(PREFIX + "*")}
    wrong = sorted(known - files.keys())
    for name, text in files.items():
        path = OUT / name
        if path.exists() and path.read_text(encoding="utf-8") == text:
            continue
        if check:
            wrong.append(name)
        else:
            path.write_text(text, encoding="utf-8")
    if not wrong:
        return 0
    print("gen_large_container_matrix: these differ from what the generator writes: "
          + ", ".join(wrong) + "; run tools/gen_large_container_matrix.py", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
