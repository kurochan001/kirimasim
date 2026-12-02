#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the random state of objects (P5.3:
docs/notes/p5-randomization-proposal.md; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_object_randstate_matrix.py           # writes the files
  tools/gen_object_randstate_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 18.13.3 to 18.13.5, 18.14; RANDOMIZE_SPEC.md, the
format of the random state; SYSTEM_TASKS.md 13): every generator is
SplitMix64; an instance's initialization generator starts at the default
seed XOR the FNV-1a hash of its name; each procedure, in declaration
order and before any static initializer, gets the next seed of it; a fork
branch gets the next seed of its parent; an object gets, when it is made,
the next seed of the generator of the process that runs new, or of the
initialization generator in a static initializer; a shallow copy keeps
the original's state. srandom(seed) sets the state to the seed's low 32
bits; get_randstate gives 16 lowercase hexadecimal digits and
set_randstate takes them back, warning and changing nothing for another
string.

The axes: where the object is made (the first procedure, the second, a
fork branch, a task, a class method, a static initializer) x what is
done (the state after new, srandom, a set_randstate round trip, a
shallow copy). One more design gives set_randstate a string it does not
take. The expected states are computed here by the rules. All are
simulation tests in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "object_randstate_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

MASK = (1 << 64) - 1
PLACES = ("first", "second", "fork", "task", "method", "static")
ACTIONS = ("new", "srandom", "roundtrip", "copy")
SEED = 1234567


def fnv1a(data):
    h = 0xCBF29CE484222325
    for byte in data:
        h = ((h ^ byte) * 0x100000001B3) & MASK
    return h


class SplitMix64:
    def __init__(self, state):
        self.state = state

    def next(self):
        self.state = (self.state + 0x9E3779B97F4A7C15) & MASK
        z = self.state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK
        return z ^ (z >> 31)


def made_state(place):
    init = SplitMix64(0 ^ fnv1a(b"top"))  # --seed 0, the instance top
    first, second = SplitMix64(init.next()), SplitMix64(init.next())
    if place == "first" or place == "task" or place == "method":
        return first.next()
    if place == "second":
        return second.next()
    if place == "fork":
        return SplitMix64(first.next()).next()
    return init.next()  # The static initializer, after the procedures.


def source(place, action):
    lines = ["class item; int v; endclass",
             "class factory; function item make(); make = new; endfunction endclass",
             "module top;", "  item a, c; string s;"]
    if place == "method":
        lines.append("  factory f;")
    if place == "static":
        lines.append("  item g = new;")
    lines.append("  task automatic make(); a = new; endtask")
    make = {"first": "a = new;", "task": "make();", "fork": "fork a = new; join",
            "method": "f = factory::new(); a = f.make();", "static": "a = g;"}
    if place == "method":
        # The factory is made in the second procedure, so the first one's
        # generator gives only the item's seed.
        make["method"] = "#1 a = f.make();"
    body = []
    if place == "second":
        lines.append("  initial begin end")
        first_body, second_body = [], ["a = new;"]
    else:
        first_body, second_body = [make[place]], []
        if place == "method":
            second_body = ["f = new;"]
    state = made_state(place)
    expected = []
    if action == "new":
        tail = ['$display("%s", a.get_randstate());']
        expected.append(f"{state:016x}")
    elif action == "srandom":
        tail = [f"a.srandom({SEED});", '$display("%s", a.get_randstate());']
        expected.append(f"{SEED & 0xFFFFFFFF:016x}")
    elif action == "roundtrip":
        tail = ["s = a.get_randstate();", "a.srandom(1);", "a.set_randstate(s);",
                '$display("%0d %s", a.get_randstate() == s, a.get_randstate());']
        expected.append(f"1 {state:016x}")
    else:
        tail = ["c = new a;", '$display("%s %0d", c.get_randstate(), c != a);']
        expected.append(f"{state:016x} 1")
    if place == "second":
        lines.append("  initial begin #1 " + " ".join(second_body + tail) + " end")
    else:
        lines.append("  initial begin " + " ".join(first_body + tail) + " end")
        lines.append("  initial begin " + " ".join(second_body) + " end")
    lines.append("endmodule")
    return lines, expected


def invalid_source():
    lines = ["class item; endclass", "module top;", "  item a; string s;",
             "  initial begin", "    a = new; s = a.get_randstate();",
             '    a.set_randstate("not a state");',
             '    $display("%0d", a.get_randstate() == s);', "  end", "endmodule"]
    return lines, ["1"]


def header(name, description, extra):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class random",
            ":type: simulation", ":lrm: 1800-2023 18.13.3 18.13.4 18.13.5 18.14", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_object_randstate_matrix.py@{VERSION}", ":top_module: top",
            *extra, "*/",
            "// Generated by tools/gen_object_randstate_matrix.py; change the generator, not this "
            "file."]


def files():
    out = {}
    for place, action in itertools.product(PLACES, ACTIONS):
        name = f"{PREFIX}{place}_{action}"
        lines, expected = source(place, action)
        where = {"first": "in the first procedure", "second": "in the second procedure",
                 "fork": "in a fork branch", "task": "in a task", "method": "in a class method",
                 "static": "in a static initializer"}[place]
        text = header(name, f"the random state of an object made {where}: {action}",
                      [f":expected_stdout: @{name}.expected"]) + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    name = f"{PREFIX}invalid"
    lines, expected = invalid_source()
    text = header(name, "set_randstate of a string get_randstate did not give warns and keeps "
                  "the state", [f":expected_stdout: @{name}.expected",
                               f":expected_stderr: @{name}.stderr"]) + lines
    row = next(i for i, l in enumerate(text, 1) if "set_randstate(" in l)
    column = text[row - 1].index("a.set_randstate") + 1
    out[f"{name}.sv"] = "\n".join(text) + "\n"
    out[f"{name}.expected"] = "\n".join(expected) + "\n"
    out[f"{name}.stderr"] = (f"{name}.sv:{row}:{column}: warning: set_randstate of a string "
                             "get_randstate did not give; the state is unchanged\n")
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
