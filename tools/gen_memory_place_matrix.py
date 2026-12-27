#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate memory files of every kind of memory (21.4, 21.5, 7.4.5).

Axes: what holds the memory (a dynamic array, a queue, an associative array
of each kind of index, rows of them, a row or a slice of an array, a property,
a member, a virtual interface, no element at all) x where it is named (the
scope, an automatic task, a ref argument) x the element type. Each design
loads the whole memory, a range downwards, a file with an address and an open
range, and writes the memory and a range of it. The expected values come from
the rules of SYSTEM_TASKS.md 7 on a model of the memory, not from a run.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
VERSION = 1
PREFIX = "memory_place_"

# tag: (type, width, four states, the words loaded, in turn)
TYPES = {
    "logic8": ("logic [7:0]", 8, True,
               ("1f", "zz", "x5", "80", "0z", "a2", "xx", "7e", "c4", "39", "5b")),
    "bit65": ("bit [64:0]", 65, False,
              ("1fedcba9876543210", "0000000000000x001", "10000000000000000", "0ffffffffffffffff",
               "0123456789abcdef0", "1z000000000000001", "00000000000000005")),
    "enum4": ("enum logic [3:0] {A = 1, B = 5, C = 9, D = 12}", 4, True, ("5", "9", "c", "1", "9")),
}

UP = list(range(2, 7))


class Memory:
    """A memory: its declaration, what makes it, its name, and its elements."""

    def __init__(self, tag, declare, make, name, rows, formal=None, keys=None, other=(),
                 types="", default=2):
        self.tag, self.declare, self.make, self.name = tag, declare, make, name
        self.rows = rows  # address -> names of its elements, or a function of it
        self.formal = formal  # A ref argument of its type, or none.
        self.keys = keys  # Of an associative array: (hexadecimal digits, last address).
        self.other = other  # Elements that are not of the memory.
        self.types = types
        self.start = default  # The address where loading starts by itself.


def fixed(name, down=False):
    return {a: [f"{name}[{a}]"] for a in (reversed(UP) if down else UP)}


MEMORIES = (
    Memory("dynamic", "T m[];", "m = new[7];", "m", {a: [f"m[{a}]"] for a in range(7)},
           "ref T x[]", default=0),
    Memory("queue", "T m[$];", "repeat (7) m.push_back(T'(1));", "m",
           {a: [f"m[{a}]"] for a in range(7)}, "ref T x[$]", default=0),
    Memory("dynamic_rows", "T m[][0:1];", "m = new[7];", "m",
           {a: [f"m[{a}][0]", f"m[{a}][1]"] for a in range(7)}, "ref T x[][0:1]", default=0),
    Memory("queue_rows", "T m[$][1:0][0:1];",
           "repeat (7) m.push_back('{'{T'(1), T'(1)}, '{T'(1), T'(1)}});", "m",
           {a: [f"m[{a}][{i}][{j}]" for i in (0, 1) for j in (0, 1)] for a in range(7)},
           "ref T x[$][1:0][0:1]", default=0),
    Memory("array_of_dynamic", "T whole[2][];", "whole[0] = new[2]; whole[1] = new[7];",
           "whole[pick]", {a: [f"whole[1][{a}]"] for a in range(7)}, "ref T x[]",
           other=("whole[0][0]", "whole[0][1]"), default=0),
    Memory("assoc_int", "T m[int];", "m[-3] = T'(1); m[4] = T'(1);", "m",
           lambda a: [f"m[{a}]"], "ref T x[int]", keys=(8, None), default=0),
    Memory("assoc_bit3", "T m[bit [2:0]];", "m[4] = T'(1);", "m",
           lambda a: [f"m[{a}]"], "ref T x[bit [2:0]]", keys=(1, 7), default=0),
    Memory("assoc_long", "T m[longint unsigned];", "m[64'h1_0000_0000] = T'(1);", "m",
           lambda a: [f"m[{a}]"], "ref T x[longint unsigned]", keys=(16, None), default=0),
    Memory("assoc_rows", "T m[byte][0:1];", "m[-1][0] = T'(1); m[-1][1] = T'(1);", "m",
           lambda a: [f"m[{a}][0]", f"m[{a}][1]"], "ref T x[byte][0:1]", keys=(2, 127), default=0),
    Memory("row", "T whole[0:1][2:6];", "", "whole[pick]", fixed("whole[1]"), "ref T x[2:6]",
           other=tuple(f"whole[0][{a}]" for a in UP)),
    Memory("row_down", "T whole[1:0][6:2];", "", "whole[pick]", fixed("whole[1]"), "ref T x[6:2]",
           other=tuple(f"whole[0][{a}]" for a in UP)),
    Memory("row_rows", "T whole[2][2:6][1:0];", "", "whole[pick]",
           {a: [f"whole[1][{a}][0]", f"whole[1][{a}][1]"] for a in UP}, "ref T x[2:6][1:0]",
           other=("whole[0][6][1]",)),
    Memory("slice", "T whole[0:8];", "", "whole[2:6]", fixed("whole"),
           other=("whole[1]", "whole[7]")),
    Memory("slice_down", "T whole[1:0][8:0];", "", "whole[pick][6:2]", fixed("whole[1]"),
           other=("whole[1][1]", "whole[1][7]", "whole[0][4]")),
    Memory("property", "holder h;", "h = new;", "h.m", fixed("h.m"), "ref T x[2:6]"),
    Memory("property_row", "holder h;", "h = new;", "h.whole[pick]", fixed("h.whole[1]"),
           "ref T x[2:6]", other=("h.whole[0][6]", "h.after")),
    Memory("property_slice", "holder h;", "h = new;", "h.whole[pick][2:6]",
           fixed("h.whole[1]"), other=("h.whole[0][6]", "h.after")),
    Memory("property_dynamic", "holder h;", "h = new; h.d = new[7];", "h.d",
           {a: [f"h.d[{a}]"] for a in range(7)}, "ref T x[]", default=0),
    Memory("member", "record_t s[2];", "", "s[pick].m", fixed("s[1].m"), "ref T x[2:6]",
           other=("s[0].m[6]", "s[1].low", "s[1].high")),
    Memory("interface_row", "virtual bus v;", "v = top.b;", "v.whole[pick]",
           fixed("v.whole[1]"), "ref T x[2:6]", other=("v.whole[0][6]",)),
    Memory("queue_row", "T whole[$][2:6];",
           "repeat (2) whole.push_back('{default: T'(1)});", "whole[pick]", fixed("whole[1]"),
           "ref T x[2:6]", other=tuple(f"whole[0][{a}]" for a in UP)),
    Memory("queue_row_slice", "T whole[$][0:8];",
           "repeat (2) whole.push_back('{default: T'(1)});", "whole[pick][2:6]", fixed("whole[1]"),
           other=("whole[1][1]", "whole[1][7]", "whole[0][4]")),
    Memory("no_row", "T whole[0:1][2:6];", "", "whole[far]", {a: [None] for a in UP},
           "ref T x[2:6]", other=tuple(f"whole[{r}][{a}]" for r in (0, 1) for a in UP)),
)


def bits_of(word, width, four):
    """The bits that a word of the file gives an element."""
    bits = "".join(c * 4 if c in "xz" else format(int(c, 16), "04b") for c in word)[-width:]
    return bits if four else bits.replace("x", "0").replace("z", "0")


def digits(bits, radix):
    """The digits that %h, %b, $writememh and $writememb write."""
    if radix == "b":
        return bits
    out = []
    bits = bits.rjust((len(bits) + 3) // 4 * 4, "0" if bits[0] in "01" else bits[0])
    for i in range(0, len(bits), 4):
        part = bits[i:i + 4]
        if set(part) <= {"0", "1"}:
            out.append(format(int(part, 2), "x"))
        elif len(set(part)) == 1:
            out.append(part[0])
        else:
            out.append("X" if "x" in part else "Z")
    return "".join(out)


class Design:
    """The statements of one design, and what they print."""

    def __init__(self, memory, kind):
        self.memory = memory
        _, self.width, self.four, self.words = TYPES[kind]
        self.next = 0
        self.state = {}
        self.body, self.expected = [], []
        self.one = format(1, f"0{self.width}b")
        for name in self.names():
            self.state[name] = self.one
        if memory.keys:
            for a in {"assoc_int": (-3, 4), "assoc_bit3": (4,), "assoc_long": (1 << 32,),
                      "assoc_rows": (-1,)}[memory.tag]:
                for name in memory.rows(a):
                    self.state[name] = self.one

    def names(self):
        rows = self.memory.rows
        inner = [] if callable(rows) else [n for a in rows for n in rows[a] if n]
        return inner + list(self.memory.other)

    def row(self, a):
        rows = self.memory.rows
        return rows(a) if callable(rows) else rows[a]

    def take(self, radix):
        word = self.words[self.next % len(self.words)]
        self.next += 1
        text = word if radix == "h" else "".join(
            c * 4 if c in "xz" else format(int(c, 16), "04b") for c in word)[-self.width:]
        return text, bits_of(word, self.width, self.four)

    def load(self, radix, label, given, pieces):
        """`pieces`: the addresses in the order of the file, a leading True for @."""
        text = []
        for named, a in pieces:
            if named:
                digits_ = 1 if self.memory.keys is None else self.memory.keys[0]
                text.append(f"@{a & ((1 << (4 * digits_)) - 1):x}")
            for name in self.row(a):
                word, bits = self.take(radix)
                text.append(word)
                if name:
                    self.state[name] = bits
        self.body += [f'    put("{" ".join(text)}");',
                      f'    $readmem{radix}("in.mem", MEMORY{given});']
        self.show(label)

    def show(self, label):
        if self.memory.keys:
            inner = [n[len("m[0]"):] for n in self.row(0)]
            self.body += [f'    $write("{label}:");',
                          "    foreach (VIEW[k]) $write(\" %0d=" + ",".join("%h" for _ in inner)
                          + '", k, ' + ", ".join(f"VIEW[k]{n}" for n in inner) + ");",
                          "    $display;"]
            entries = {}
            for name, bits in self.state.items():
                key, rest = name[2:].split("]", 1)
                entries.setdefault(int(key), []).append((rest, digits(bits, "h")))
            self.expected.append(f"{label}:" + "".join(
                f" {k}=" + ",".join(v for _, v in sorted(entries[k])) for k in sorted(entries)))
            return
        names = self.names()
        self.body.append(f'    $display("{label}: ' + " ".join("%h" for _ in names) + '", '
                         + ", ".join(names) + ");")
        self.expected.append(f"{label}: " + " ".join(digits(self.state[n], "h") for n in names))

    def save(self, radix, label, given, addresses):
        self.body += [f'    $writemem{radix}("out.mem", MEMORY{given});', f'    get("{label}");']
        words = []
        for a in addresses:
            if self.memory.keys:
                if self.row(a)[0] not in self.state:
                    continue
                words.append(f"@{a & ((1 << (4 * self.memory.keys[0])) - 1):x}")
            for name in self.row(a):
                missing = ("x" if self.four else "0") * self.width
                words.append(digits(self.state[name] if name else missing, radix))
        self.expected.append(f"{label}: " + " ".join(words))


def test(memory, place, kind):
    name = f"{PREFIX}{memory.tag}_{place}_{kind}"
    d = Design(memory, kind)
    first = memory.start
    plain = lambda addresses: [(False, a) for a in addresses]
    if memory.keys:
        last = memory.keys[1]
        d.load("h", "whole", "", plain(range(first, first + 3)))
        d.load("b", "down", ", 6, 4", plain((6, 5, 4)))
        d.load("h", "address", "", [(False, 0), (True, 5), (False, 6)])
        if memory.tag in ("assoc_int", "assoc_rows"):
            d.load("h", "negative", ", -4, -1", [(True, -2), (False, -1)])
        d.load("b", "from", ", 5", plain((5, 6, 7) if last == 7 else (5, 6)))
        known = sorted({int(n[2:].split("]")[0]) for n in d.state})
        d.save("h", "saved", "", known)
        d.save("b", "saved down", ", 6, 1", (6, 5, 4, 3, 2, 1))
    else:
        addresses = sorted(memory.rows)
        end = addresses[-1]
        d.load("h", "whole", "", plain(addresses))
        d.load("b", "down", f", {end - 1}, {end - 3}", plain((end - 1, end - 2, end - 3)))
        d.load("h", "address", "", [(False, first), (True, end - 1), (False, end)])
        d.load("b", "from", f", {end - 1}", plain((end - 1, end)))
        d.save("h", "saved", "", addresses)
        d.save("b", "saved down", f", {end}, {end - 2}", (end, end - 1, end - 2))
    typename = TYPES[kind][0]
    lines = ["/*", f":name: {name}", ":description: a memory file of a memory held as the name says",
             ":tags: proc", ":type: simulation", ":lrm: 1800-2023 21.4 21.5 7.4.5",
             ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
             f":generator: gen_memory_place_matrix.py@{VERSION}", ":top_module: top",
             f":expected_stdout: @{name}.expected", "*/",
             "// Generated by tools/gen_memory_place_matrix.py; edit the generator.",
             f"package p;\n  typedef {typename} T;\nendpackage"]
    used = memory.declare.split()[0]
    if used == "virtual":
        lines += ["interface bus;", "  p::T whole[0:1][2:6];", "endinterface"]
    lines += ["module top;", "  import p::*;"]
    if used == "virtual":
        lines.append("  bus b();")
    if used == "holder":
        lines += ["  class holder;", "    T m[2:6], whole[0:1][2:6], after, d[];", "  endclass"]
    if used == "record_t":
        lines.append("  typedef struct { T low, m[2:6], high; } record_t;")
    lines += ["  int pick = 1, far = 9;",
              "  function automatic void put(string text);",
              '    int fd = $fopen("in.mem", "w");', '    $fdisplay(fd, "%s", text);',
              "    $fclose(fd);", "  endfunction",
              "  function automatic void get(string label);",
              '    string word;', '    int fd = $fopen("out.mem", "r");',
              '    $write("%s:", label);',
              '    while ($fscanf(fd, "%s", word) == 1) $write(" %s", word);',
              "    $display;", "    $fclose(fd);", "  endfunction"]
    make = [f"    {memory.make}"] if memory.make else []
    make += [f"    {n} = T'(1);" for n in d.names()]
    local = place == "local"
    argument = place == "ref"
    named = "x" if argument else memory.name
    body = [line.replace("MEMORY", named).replace("VIEW", "m") for line in d.body]
    if not local:
        lines.append(f"  {memory.declare}")
    if argument:
        lines += [f"  task automatic run({memory.formal});"] + body + ["  endtask",
                  "  initial begin"] + make + [f"    run({memory.name});", "  end"]
    elif local:
        lines += ["  task automatic run;", f"    {memory.declare}"] + make + body + [
            "  endtask", "  initial run;"]
    else:
        lines += ["  initial begin"] + make + body + ["  end"]
    lines.append("endmodule")
    return {name + ".sv": "\n".join(lines) + "\n", name + ".expected": "\n".join(d.expected) + "\n"}


def designs():
    kinds = list(TYPES)
    for k, memory in enumerate(MEMORIES):
        for kind in kinds:
            yield test(memory, "scope", kind)
        yield test(memory, "local", kinds[k % 3])
        if memory.formal:
            yield test(memory, "ref", kinds[(k + 1) % 3])


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    files = {name: text for design in designs() for name, text in design.items()}
    stale = {p.name for p in OUT.glob(PREFIX + "*")} - files.keys()
    if args.check:
        bad = sorted(stale) + [name for name, text in files.items() if not (OUT / name).exists() or
                               (OUT / name).read_text(encoding="utf-8") != text]
        for name in bad:
            print(f"{name}: run tools/gen_memory_place_matrix.py", file=sys.stderr)
        return int(bool(bad))
    for name in stale:
        (OUT / name).unlink()
    for name, text in files.items():
        (OUT / name).write_text(text, encoding="utf-8")
    print(f"{len(files) // 2} designs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
