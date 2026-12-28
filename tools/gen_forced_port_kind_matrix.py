#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of forces at ports between nets of two kinds
(TEST_SUITE.md, "Mechanism matrix").

  tools/gen_forced_port_kind_matrix.py           # writes the files
  tools/gen_forced_port_kind_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 6.6, 10.6.2, 23.3.3.7, 28.12, 28.15; SCHEDULER_SPEC.md
14.4): the nets on both sides of a port take one kind, which Table 23-1
gives. That a force names one of them changes no value but those that it
shows on: the named net and the one after it. A net after the port has a
value of its own only if it is declared with one; otherwise it shows a z that
is forced on the net before it. It shows any other value that is forced there,
whatever its own strength.

The axes: the kind inside x the kind outside, the direction of the port, and
what the nets are. A design has one inner kind and every outer one. All are
simulation tests in tests/suite/ports/.
"""

import argparse
import itertools
import sys
from pathlib import Path

from gen_port_kind_matrix import effective
from gen_resolution_matrix import KINDS, resolved

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "ports"
PREFIX = "forced_port_kinds_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

OWN = ("tri0", "tri1", "supply0", "supply1", "trireg")
# The description, the type of the inner net, that of the outer one, the part
# of the outer net that the port takes, the selects that the drivers give a
# value, and the bits in the text of each side.
NETS = {
    "scalar": ("scalars", "", "", "", [""]),
    "vector": ("vectors", " [1:0]", " [1:0]", "", [""]),
    "structure": ("unpacked structures", " pair_t", " pair_t", "", [".x", ".y"]),
    "bit": ("a bit of a vector outside", "", " [2:0]", "[1]", [""]),
    # The port of this kind is inside another module, whose port is a wire.
    "chain": ("scalars through a wire", "", "", "", [""]),
}
WIDTH = {"scalar": 1, "vector": 2, "structure": 1, "bit": 1, "chain": 1}


def one_kind(inner, outer):
    """Table 23-1, with trireg nets."""
    if outer == "trireg":
        return inner if inner in OWN else "trireg"
    return effective(inner, outer)


class Net:
    """The net before a port and the one after it."""

    def __init__(self, kind, after):
        self.kind = kind
        self.own = after in OWN and kind in OWN
        self.held = "x"
        self.drivers = ("z", "z")
        self.forced = {}

    def before(self):
        if "before" in self.forced:
            return self.forced["before"]
        drivers = [(v, 6, 6) for v in self.drivers]
        if self.kind != "trireg":
            return resolved(self.kind, drivers)
        if self.drivers != ("z", "z"):
            self.held = resolved("wire", drivers)
        return self.held

    def after(self):
        if "after" in self.forced:
            return self.forced["after"]
        value = self.before()
        return resolved(self.kind, []) if value == "z" and self.own else value


def pair(net, inner, outer, direction):
    """The body of a module with one port, and what each step shows of it."""
    _, inside, outside, part, selects = NETS[net]
    kind = one_kind(inner, outer)
    model = Net(kind, inner if direction == "input" else outer)
    drivers = [f"assign {'w' + part if direction == 'input' else 'p'}{sel} = {{2{{top.{d}}}}};"
               if net == "vector" else
               f"assign {'w' + part if direction == 'input' else 'p'}{sel} = top.{d};"
               for sel in selects for d in "ab"]
    leaf = [f"module leaf_{outer}({direction} {inner}{inside} p);",
            *(drivers if direction == "output" else []), "endmodule"]
    if net == "chain":
        leaf[0] = leaf[0].replace("leaf_", "end_")
        leaf += [f"module leaf_{outer}({direction} wire p);", f"  end_{outer} l(p);", "endmodule"]
    names = [f"w{part}", "u.p"]
    if direction == "output":
        names.reverse()
    before, after = names
    ones = lambda v: "".join(f" force {{}}{sel} = {WIDTH[net]}'b{v * WIDTH[net]};"
                             for sel in selects)
    drop = "".join(f" release {{}}{sel};" for sel in selects)
    body = [f"module pair_{outer};", f"  {outer}{outside} w;", f"  leaf_{outer} u(w{part});",
            *(f"  {d}" for d in drivers if direction == "input"),
            "  always @(top.step) case (top.step)",
            f"    1: begin{ones('1').format(*[after] * len(selects))} end",
            f"    2: begin{ones('0').format(*[after] * len(selects))} end",
            f"    3: begin{drop.format(*[after] * len(selects))} end"]
    # What a trireg net holds after a force is not looked at here.
    if kind != "trireg":
        body += [f"    {step}: begin{ones(value).format(*[before] * len(selects))} end"
                 for step, value in BEFORE.items()]
        body.append(f"    5: begin{drop.format(*[before] * len(selects))} end")
    body += ["  endcase", "endmodule"]
    if net == "chain" and direction == "input":
        names[1] = "u.l.p"
    shown = [f"{name}{sel}" for name in names for sel in selects]
    if net == "bit":
        shown = [f"pair_{outer}s.w", f"pair_{outer}s.u.p"]
    else:
        shown = [f"pair_{outer}s.{s}" for s in shown]
    return leaf + body, shown, model


# The value that a step forces on the net before the port.
BEFORE = {4: "z", 6: "1", 7: "0", 8: "x"}
# The two drivers and the step of each line.
STEPS = [("0", "0", 0), ("1", "1", 0), ("0", "1", 0), ("1", "0", 0), ("z", "z", 0), ("0", "z", 0),
         ("z", "1", 0), ("z", "z", 0), ("x", "z", 0), ("0", "0", 0), ("0", "0", 1), ("1", "0", 1),
         ("1", "1", 2), ("z", "z", 2), ("0", "0", 3), ("1", "z", 3), ("1", "1", 4), ("1", "1", 5),
         ("z", "z", 5), ("0", "0", 6), ("1", "1", 7), ("0", "1", 8), ("1", "0", 5)]


def design(net, inner, direction):
    lines, stdout = [], []
    if net == "structure":
        lines.append("typedef struct {logic x; logic y;} pair_t;")
    rows = []
    for outer in KINDS + ["trireg"]:
        # A bit of a trireg vector keeps its own kind (SIR_SPEC.md 3.5).
        if net == "bit" and "trireg" in (inner, outer):
            continue
        text, shown, model = pair(net, inner, outer, direction)
        lines += text
        rows.append((outer, shown, model))
    lines += ["module top;", "  logic a = 1'bz, b = 1'bz;", "  int step = 0;"]
    lines += [f"  pair_{outer} pair_{outer}s();" for outer, _, _ in rows]
    lines += ["  task show();", "    #1;"]
    for outer, shown, _ in rows:
        lines.append(f"    $write(\" {outer}:{'%b' * (len(shown) // 2)}/{'%b' * (len(shown) // 2)}\", "
                     f"{', '.join(shown)});")
    lines += ["    $display;", "  endtask", "  initial begin", "    show();"]

    def show():
        line = ""
        for outer, shown, model in rows:
            before, after = model.before(), model.after()
            count = WIDTH[net] * len(NETS[net][4])
            texts = [before * count, after * count]
            if net == "bit":
                outside = before if direction == "input" else after
                rest = resolved(outer, [])
                texts = [rest + outside + rest, after if direction == "input" else before]
            line += f" {outer}:{'/'.join(texts)}"
        stdout.append(line)

    show()
    for a, b, step in STEPS:
        lines.append(f"    a = 1'b{a}; b = 1'b{b}; step = {step}; show();")
        for _, _, model in rows:
            model.drivers = (a, b)
            model.forced = {1: {"after": "1"}, 2: {"after": "0"}}.get(step, {})
            if step in BEFORE and model.kind != "trireg":
                model.forced = {"before": BEFORE[step]}
        show()
    lines += ["  end", "endmodule"]
    return lines, stdout


def files():
    out = {}
    for net, inner, direction in itertools.product(NETS, KINDS + ["trireg"], ("input", "output")):
        if net == "bit" and inner == "trireg":
            continue
        name = f"{PREFIX}{net}_{inner}_{direction}"
        lines, stdout = design(net, inner, direction)
        header = [
            "/*", f":name: {name}",
            f":description: A force at an {direction} port of kind {inner} between {NETS[net][0]} "
            "changes no kind of a net",
            ":tags: ports", ":type: simulation",
            ":lrm: 1800-2023 6.6 10.6.2 23.3.3.7 28.12 28.15", ":oracle: spec", ":spec_check: ai",
            ":fourstate: yes", ":nondeterministic: no", ":issue: #450",
            f":generator: gen_forced_port_kind_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_forced_port_kind_matrix.py; change the generator, not this "
            "file."]
        out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(stdout) + "\n"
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
