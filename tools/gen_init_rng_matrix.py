#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of initialization RNGs (1800-2023 18.14.1;
SYSTEM_TASKS.md 13.2; UNSPECIFIED_BEHAVIOR K1; TEST_SUITE.md).

  tools/gen_init_rng_matrix.py           # writes the files
  tools/gen_init_rng_matrix.py --check   # exit 1 if a file differs

The rules: every module instance, interface instance, program instance
and package has an initialization RNG, and every one starts from the
default seed (--seed, 0 when not given). The procedures of an instance
take their RNGs from it in declaration order, one step each, before any
static initializer draws; a $urandom in a static initializer then takes
the next step's upper 32 bits, and an object made by a static
initializer the next step as its seed. A procedure's $urandom is the
upper 32 bits of its RNG's next step. The steps are SplitMix64's
(SYSTEM_TASKS.md 13.1), computed here, so the oracle is the rule, not
kirimasim's output.

The axes: where (the top module itself, two instances of a module, two
at different depths, two interface instances, two program instances, two
packages) x what draws (the first and the second procedure, a static
initializer, and an object made by a static initializer, whose
randomize() gives the same values in every peer) x the seed (0 and 7).
All are simulation tests in tests/suite/proc/.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "init_rng_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

MASK = (1 << 64) - 1


class Rng:
    """SplitMix64, as SYSTEM_TASKS.md 13.1 gives it."""

    def __init__(self, state):
        self.state = state & MASK

    def next(self):
        self.state = (self.state + 0x9E3779B97F4A7C15) & MASK
        z = self.state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK
        return z ^ (z >> 31)

    def draw(self):
        return self.next() >> 32


def scope_values(seed, procedures):
    """The values of a scope with the given number of procedures, the
    first two of which draw $urandom once, and the static initializer
    `s = $urandom`: (v1, v2, s)."""
    init = Rng(seed)
    procs = [Rng(init.next()) for _ in range(procedures)]
    return procs[0].draw(), procs[1].draw(), init.draw()


# The class of the objects, and a package the peers compare them through.
COMMON = ["package types;", "  class item;", "    rand bit [7:0] x, y;",
          "    constraint c { x < y; }", "  endclass", "endpackage",
          "package shared;", "  bit seen;", "  bit [7:0] x, y;", "endpackage"]
# A scope's draws: two procedures, a static initializer and an object made
# by one; the third procedure, after #D, randomizes the object and prints
# the values, then compares the object with the first peer's.
BODY = ["int unsigned v1, v2;", "int unsigned s = $urandom;", "types::item o = new;", "initial v1 = $urandom;",
        "initial v2 = $urandom;", "initial begin", "  #D;", "  void'(o.randomize());",
        '  $display("%0d %0d %0d", v1, v2, s);',
        '  if (shared::seen) $display("%0d", shared::x == o.x && shared::y == o.y);',
        "  else begin shared::seen = 1; shared::x = o.x; shared::y = o.y; end", "end"]
PROCEDURES = 3


def unit(keyword, name):
    return ([f"{keyword} {name} #(parameter int D = 1);"] + [f"  {line}" for line in BODY]
            + [f"end{keyword}"])


def places():
    # (key, description, declarations, the top module's lines, peers)
    yield ("module", "two instances of a module start from the same seed",
           unit("module", "m"), ["m #(1) u1();", "m #(2) u2();"], 2)
    yield ("depth", "instances at different depths start from the same seed",
           unit("module", "m") + ["module w;", "  m #(1) i();", "endmodule"],
           ["w u1();", "m #(2) u2();"], 2)
    yield ("interface", "two interface instances start from the same seed",
           unit("interface", "ifc"), ["ifc #(1) u1();", "ifc #(2) u2();"], 2)
    yield ("program", "two program instances start from the same seed",
           unit("program", "pg"), ["pg #(1) u1();", "pg #(2) u2();"], 2)
    yield ("top", "the top module's procedures and initializers draw from the seed",
           [], ["parameter int D = 1;"] + BODY, 1)


def files():
    out = {}
    for seed in (0, 7):
        tail = "" if seed == 0 else f"_seed{seed}"
        args = [] if seed == 0 else [f":args: --seed={seed}"]
        v1, v2, s = scope_values(seed, PROCEDURES)
        for key, description, decls, tops, peers in places():
            name = f"{PREFIX}{key}{tail}"
            lines = COMMON + decls + ["module top;"] + [f"  {t}" for t in tops] + ["endmodule"]
            out[f"{name}.sv"] = "\n".join(header(name, description, seed, args) + lines) + "\n"
            out[f"{name}.expected"] = f"{v1} {v2} {s}\n" + ("1\n" if peers == 2 else "")
            if peers == 2:
                out[f"{name}.expected"] = f"{v1} {v2} {s}\n{v1} {v2} {s}\n1\n"
        # Two packages: no procedures, so s is the first step.
        name = f"{PREFIX}package{tail}"
        s = Rng(seed).draw()
        lines = COMMON
        for p in ("pa", "pb"):
            lines = lines + [f"package {p};", "  int unsigned s = $urandom;", "  types::item o = new;",
                         "endpackage"]
        lines += ["module top;", "  initial begin", "    void'(pa::o.randomize());",
                  "    void'(pb::o.randomize());", '    $display("%0d %0d", pa::s, pb::s);',
                  '    $display("%0d", pa::o.x == pb::o.x && pa::o.y == pb::o.y);', "  end",
                  "endmodule"]
        out[f"{name}.sv"] = "\n".join(
            header(name, "two packages start from the same seed", seed, args) + lines) + "\n"
        out[f"{name}.expected"] = f"{s} {s}\n1\n"
    return out


def header(name, description, seed, args):
    return ["/*", f":name: {name}",
            f":description: {description} (initialization RNG, --seed={seed})",
            ":tags: proc random", ":type: simulation", ":lrm: 1800-2023 18.13 18.14 18.14.1",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_init_rng_matrix.py@{VERSION}", ":top_module: top", *args,
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_init_rng_matrix.py; change the generator, not this file."]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT)
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in args.out.glob(PREFIX + "*")} if args.out.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = args.out / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(args.out / name)
        if not args.check:
            (args.out / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
