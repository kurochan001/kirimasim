#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Checks randomize() on random sets of constraints (TEST_SUITE.md, "Random
constraints"; IEEE 1800-2023 18.5, 18.6.1, 18.6.3).

  tools/random_constraints.py --kirimasim K [--first N] [--count N]
  tools/random_constraints.py --print SEED    # one program

A seed gives one program, the same on every machine. Its class has a set of
random variables and constraints, and a function `holds` with the same
expressions, which the VM evaluates as ordinary ones (11.4). The program
judges itself:

- the values of a call that returns 1 meet every hard constraint;
- a call returns 0 only when no values do. A narrow set (up to 12 random
  bits) is searched in full, a wide one (up to 48) at 30,000 random places;
- of up to 12 solutions of a narrow set, 200 calls give each. The sets with
  a soft constraint, which may exclude some, are not asked for this.

Half of the seeds are wide: these need the external solver, or what
kirimasim knows about ranges.
"""

import argparse
import concurrent.futures
import os
import random
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import NamedTuple

CALLS = {False: 200, True: 12}
MOST_LISTED = 12


class Variable(NamedTuple):
    name: str
    width: int
    signed: bool
    kind: str  # plain, enum, struct or array.
    part: int  # The bits of a structure's low member, or of an element.


class Program:
    """The program of one seed."""

    def __init__(self, seed):
        self.rng = random.Random(seed)
        self.wide = seed % 2 == 0
        self.types, self.declared, self.variables = [], [], []
        self.items, self.checks = [], []
        self.soft = False
        self.declare()
        self.constrain()

    def declare(self):
        r = self.rng
        left = r.choice([20, 28, 36, 48] if self.wide else [6, 8, 10, 12])
        widths = [4, 6, 8, 12, 16, 20] if self.wide else [1, 2, 3, 4, 5, 6]
        while left > 0 and len(self.variables) < 5:
            width = min(r.choice(widths), left)
            left -= width
            name = "abcde"[len(self.variables)]
            static = "static " if r.random() < 0.2 else ""
            kind = r.random()
            if kind < 0.12 and width >= 2:
                values = r.sample(range(2 ** min(width, 12)), r.randint(2, 4))
                names = ", ".join(f"{name.upper()}{i} = {v}" for i, v in enumerate(values))
                self.types.append(f"typedef enum bit [{width - 1}:0] {{{names}}} {name}_t;")
                self.declared.append(f"{static}rand {name}_t {name};")
                self.variables.append(Variable(name, width, False, "enum", 0))
            elif kind < 0.25 and width >= 2:
                low = r.randint(1, width - 1)
                self.declared.append(f"{static}rand struct packed {{bit [{width - low - 1}:0] hi; "
                                     f"bit [{low - 1}:0] lo;}} {name};")
                self.variables.append(Variable(name, width, False, "struct", low))
            elif kind < 0.4 and width >= 2 and width % 2 == 0:
                self.declared.append(f"rand bit [{width // 2 - 1}:0] {name}[2];")
                self.variables.append(Variable(name, width, False, "array", width // 2))
            else:
                signed = r.random() < 0.35
                self.declared.append(f"{static}rand bit {'signed ' if signed else ''}[{width - 1}:0] {name};")
                self.variables.append(Variable(name, width, signed, "plain", 0))

    def plain(self):
        return [v for v in self.variables if v.kind == "plain" and not v.signed]

    def operand(self):
        r, v = self.rng, self.rng.choice(self.variables)
        if v.kind == "struct" and r.random() < 0.6:
            return f"{v.name}.{r.choice(['hi', 'lo'])}"
        if v.kind == "array":
            if r.random() < 0.25 and self.plain():
                return f"{v.name}[{self.plain()[0].name}[0]]"
            return f"{v.name}[{r.randint(0, 1)}]"
        if v.kind == "plain" and v.width > 1 and r.random() < 0.2:
            return f"{v.name}[{r.randrange(v.width)}]"
        return v.name

    def value(self, depth):
        r = self.rng
        if depth <= 0 or r.random() < 0.25:
            if r.random() < 0.75:
                return self.operand()
            width = r.choice([2, 3, 4, 5, 8])
            number = r.randrange(2 ** width)
            return r.choice([f"{number}", f"{width}'d{number}", f"(-{number})", f"{width}'sd{number}"])
        a, b = self.value(depth - 1), self.value(depth - 1)
        kind = r.random()
        if kind < 0.6:
            return f"({a} {r.choice(['+', '-', '*', '&', '|', '^', '+', '-'])} {b})"
        if kind < 0.7:
            return f"({a} {r.choice(['<<', '>>', '>>>'])} {r.randint(0, 3)})"
        if kind < 0.78:
            return f"({a} {r.choice(['/', '%'])} {r.randint(1, 5)})"
        if kind < 0.86:
            return f"({r.choice(['~', '-'])}{a})"
        if kind < 0.93:
            return f"({self.condition(depth - 1)} ? {a} : {b})"
        return f"{{{self.operand()}, {self.operand()}}}"

    def condition(self, depth):
        r = self.rng
        kind = r.random()
        if kind < 0.6 or depth <= 0:
            compare = r.choice(["==", "!=", "<", "<=", ">", ">="])
            return f"({self.value(depth - 1)} {compare} {self.value(depth - 1)})"
        if kind < 0.72:
            return f"({self.condition(depth - 1)} {r.choice(['&&', '||'])} {self.condition(depth - 1)})"
        if kind < 0.78:
            return f"(!{self.condition(depth - 1)})"
        low = r.randint(0, 12)
        return (f"({self.value(depth - 1)} inside {{{r.randint(0, 15)}, "
                f"[{low}:{low + r.randint(0, 9)}]}})")

    def item(self):
        r = self.rng
        kind = r.random()
        if kind < 0.6:
            a = self.condition(2)
            self.add(f"{a};", a)
        elif kind < 0.75:
            a, b = self.condition(1), self.condition(1)
            self.add(f"{a} -> {b};", f"(!{a} || {b})")
        elif kind < 0.87:
            a, b, c = self.condition(1), self.condition(1), self.condition(1)
            self.add(f"if ({a}) {b}; else {c};", f"({a} ? {b} : {c})")
        elif kind < 0.94 and self.plain():
            v = self.plain()[0]
            low = r.randrange(2 ** v.width)
            high, other = r.randrange(low, 2 ** v.width), r.randrange(2 ** v.width)
            weight = r.randint(0, 2)
            other_too = f", {other}" if weight else ""  # A weight of 0 excludes it (18.5.3).
            self.add(f"{v.name} dist {{[{low}:{high}] :/ {r.randint(1, 5)}, {other} := {weight}}};",
                     f"({v.name} inside {{[{low}:{high}]{other_too}}})")
        elif len(self.plain()) > 1:
            names = [v.name for v in self.plain() if v.width == self.plain()[0].width]
            if len(names) > 1:
                self.add(f"unique {{{', '.join(names)}}};",
                         " && ".join(f"({a} != {b})" for i, a in enumerate(names) for b in names[i + 1:]))

    def add(self, item, check):
        self.items.append(item)
        self.checks.append(check)

    def constrain(self):
        r = self.rng
        for _ in range(r.randint(1, 4)):
            self.item()
        self.checks = self.checks or ["1"]
        first = self.variables[0]
        if r.random() < 0.3:
            self.soft = True
            self.items.append(f"soft {first.name}{'[0]' if first.kind == 'array' else ''} == {r.randint(0, 9)};")
        ordered = [v.name for v in self.variables if v.kind != "array"]
        if r.random() < 0.2 and len(ordered) > 1:
            self.items.append(f"solve {ordered[0]} before {ordered[1]};")

    def text(self):
        total = sum(v.width for v in self.variables)
        into, out, at = [], [], 0
        for v in self.variables:
            if v.kind == "array":
                for k in range(2):
                    into.append(f"{v.name}[{k}] = all[{at + k * v.part}+:{v.part}];")
                    out.append(f"all[{at + k * v.part}+:{v.part}] = {v.name}[{k}];")
            else:
                into.append(f"if (!$cast({v.name}, int'(all[{at}+:{v.width}]))) return 0;" if v.kind == "enum"
                            else f"{v.name} = all[{at}+:{v.width}];")
                out.append(f"all[{at}+:{v.width}] = {v.name};")
            at += v.width
        calls = CALLS[self.wide]
        if self.wide:
            search = f"""    if (failed != 0)
      for (int i = 0; i < 30000 && solutions == 0; i++)
        if (p.set({total}'({{$urandom, $urandom}} >> $urandom_range(40))) && p.holds()) solutions++;
    if (failed != 0 && (failed != {calls} || solutions != 0)) $display("a call failed though there is a solution");
"""
        else:
            few = "" if self.soft else f"""    if (solutions <= {MOST_LISTED} && seen.size() != solutions)
      $display("%0d of %0d solutions came", seen.size(), solutions);
"""
            search = f"""    for (int unsigned i = 0; i < 2 ** {total}; i++) solutions += p.set({total}'(i)) && p.holds();
    if (failed != (solutions == 0 ? {calls} : 0)) $display("%0d calls failed, %0d solutions", failed, solutions);
{few}"""
        lines = "\n".join(self.types)
        members = "\n  ".join(self.declared)
        items = "\n    ".join(self.items)
        return f"""{lines}
class set;
  {members}
  constraint k {{
    {items}
  }}
  function bit holds(); return {" && ".join(self.checks)}; endfunction
  function bit set(bit [{total - 1}:0] all); {" ".join(into)} return 1; endfunction
  function bit [{total - 1}:0] get(); bit [{total - 1}:0] all; {" ".join(out)} return all; endfunction
endclass
module top;
  set o = new, p = new;
  int solutions, failed, wrong;
  bit seen[bit [{total - 1}:0]];
  initial begin
    repeat ({calls})
      if (!o.randomize()) failed++;
      else begin wrong += !o.holds(); seen[o.get()] = 1; end
    if (wrong != 0) $display("%0d calls gave values that break a constraint", wrong);
{search}    $display("judged");
  end
endmodule
"""


def judge(kirimasim, seed):
    """What is wrong with the run of a seed, and its program."""
    text = Program(seed).text()
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder) / f"seed{seed}.sv"
        source.write_text(text, encoding="utf-8")
        try:
            done = subprocess.run([kirimasim, str(source)], cwd=folder, capture_output=True, text=True,
                                  errors="replace", check=False, timeout=120)
        except subprocess.TimeoutExpired:
            return "no end within 120 s", text
    said = done.stdout.splitlines()
    if done.returncode == 0 and said == ["judged"]:
        return "", text
    errors = [line for line in done.stderr.splitlines() if "error" in line]
    return "; ".join([line for line in said if line != "judged"] or errors[:1]
                     or [f"exit code {done.returncode}"]), text


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", type=lambda p: str(Path(p).resolve()))
    ap.add_argument("--first", type=int, default=1, help="the first seed (default 1)")
    ap.add_argument("--count", type=int, default=60, help="how many seeds (default 60)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--out", type=Path, help="keep the programs that fail here")
    ap.add_argument("--print", type=int, metavar="SEED", dest="seed", help="print one program")
    args = ap.parse_args()
    if args.seed is not None:
        print(Program(args.seed).text(), end="")
        return 0
    if not args.kirimasim:
        ap.error("--kirimasim is needed")
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        seeds = range(args.first, args.first + args.count)
        for seed, (wrong, text) in zip(seeds, pool.map(lambda s: judge(args.kirimasim, s), seeds)):
            if not wrong:
                continue
            failed += 1
            print(f"seed {seed}: {re.sub(r'/[^ ]*/', '', wrong)}")
            if args.out:
                args.out.mkdir(parents=True, exist_ok=True)
                (args.out / f"constraints{seed}.sv").write_text(text, encoding="utf-8")
    print(f"random constraints: {args.count} seeds from {args.first}, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
