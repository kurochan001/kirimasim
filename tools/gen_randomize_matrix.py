#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of randomize() (P5.3: RANDOMIZE_SPEC.md, the tests
of the distributions, "Mechanism matrices"; TEST_SUITE.md).

  tools/gen_randomize_matrix.py           # writes the files
  tools/gen_randomize_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 18.5 to 18.9; RANDOMIZE_SPEC.md): randomize() gives 1
and values that meet every active constraint of the object's own class
chain, of its rand handles' objects and of with {...}; a soft constraint
holds whenever it can (18.5.13); an inactive variable keeps its value
(18.8) and an inactive block constrains nothing (18.9); a contradiction
gives 0 and changes no variable (18.6.3). Each test randomizes 20 times
and checks every result with an ordinary expression of the same
constraint, so the oracle is the rule, not kirimasim's choices.

The axes: the random variables (unsigned and signed vectors, a packed
structure, a variable of a rand handle's object) x the constraint form
(relations, inside, dist, implication, if/else, soft, solve before,
operators and selects) x where the call is (randomize() in a method,
through the object's handle, through a base class's handle of a derived
object, with {...}). Then per variable kind: rand_mode, constraint_mode,
and a contradiction at each place, with the warning, and with
--randomize-fail=error, which ends the run as a run-time error of the
design (exit code 2). Two more: a block hidden by a derived class's of
the same name constrains nothing (18.5.2), and switching it off through a
base class's handle switches off the one that hides it (18.9).
std::randomize(x, y) with {...} of module variables meets every form for
the unsigned, signed and packed-structure kinds (18.12), and gives 0 and
changes nothing at a contradiction; a random variable of an enumeration
takes its named values only (18.3), through randomize() and
std::randomize. All are simulation tests in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "randomize_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 4

# The variables: declarations, and the names X and Y stand for.
KINDS = {
    "vector": (["rand bit [3:0] x;", "rand bit [3:0] y;"], "x", "y"),
    "signed": (["rand bit signed [3:0] x;", "rand bit signed [3:0] y;"], "x", "y"),
    "struct": (["rand pair_t x;", "rand bit [3:0] y;"], "x", "y"),
    "handle": (["rand leaf h;", "rand bit [3:0] y;", "function new(); h = new; endfunction"],
               "h.x", "y"),
}
# The constraint form, written with X and Y, and the check of it.
FORMS = {
    "relation": ("X < Y; Y < 9;", "X < Y && Y < 9"),
    "inside": ("X inside {1, [3:5], 7}; Y inside {[0:2]};",
               "X inside {1, [3:5], 7} && Y inside {[0:2]}"),
    "dist": ("X dist {1 := 1, [3:4] :/ 2}; Y == X + 1;", "X inside {1, [3:4]} && Y == X + 1"),
    "implication": ("X > 2 -> Y == 0; X < 6;", "(!(X > 2) || Y == 0) && X < 6"),
    "ifelse": ("if (X[0]) Y == 1; else Y == 2;", "(X[0] ? Y == 1 : Y == 2)"),
    "soft": ("soft X == 3; Y != X;", "X == 3 && Y != X"),
    "solve": ("solve X before Y; X != 0 -> Y == 0;", "X == 0 || Y == 0"),
    "operators": ("(X ^ Y) == 4'b1010; X[3:2] == 2'b01;",
                  "(X ^ Y) == 4'b1010 && X[3:2] == 2'b01"),
}
PLACES = ("method", "handle", "base", "with")


def fill(text, kind):
    _, x, y = KINDS[kind]
    return text.replace("X", x).replace("Y", y)


def classes(kind, block, extra=()):
    decls = KINDS[kind][0]
    lines = ["typedef struct packed { bit [1:0] hi; bit [1:0] lo; } pair_t;",
             "class leaf;", "  rand bit [3:0] x;", "endclass",
             "class base;", *("  " + d for d in decls)]
    if block:
        lines.append(f"  constraint c {{ {block} }}")
    lines += [*("  " + e for e in extra), "endclass"]
    return lines


def source(kind, form, place):
    constraint, check = (fill(s, kind) for s in FORMS[form])
    block = None if place == "with" else constraint
    extra = [f"virtual function int check(); return {check}; endfunction",
             "function int go(); return randomize(); endfunction"]
    lines = classes(kind, block, extra)
    # A derived class adds a variable and a constraint of its own, which
    # randomize() through a base handle still meets (18.5).
    lines += ["class item extends base;", "  rand bit [1:0] z;", "  constraint cz { z == 2; }",
              "  virtual function int check(); return super.check() && z == 2; endfunction",
              "endclass"]
    call = {"method": "o.go()", "handle": "o.randomize()", "base": "b.randomize()",
            "with": f"o.randomize() with {{ {constraint} }}"}[place]
    lines += ["module top;", "  item o = new;", "  base b;", "  initial begin",
              "    int ok, bad;", "    b = o;", "    repeat (20) begin",
              f"      if ({call}) ok++;", "      if (!o.check()) bad++;", "    end",
              '    $display("%0d %0d", ok, bad);', "  end", "endmodule"]
    return lines, ["20 0"]


def mode_source(kind, mode):
    x, y = KINDS[kind][1], KINDS[kind][2]
    if mode == "rand_mode":
        # x keeps 2, so y is above it every time.
        lines = classes(kind, f"{x} < {y};",
                        [f"function int check(); return {x} < {y}; endfunction"])
        body = [f"    o.{x} = 2;", f"    o.{x}.rand_mode(0);", "    repeat (20) begin",
                "      if (o.randomize()) ok++;", f"      if (!o.check() || o.{x} != 2) bad++;",
                "    end"]
        expected = "20 0"
    else:
        # Two blocks that contradict each other: with one inactive, the
        # other holds every time; then the other way round.
        lines = classes(kind, f"{x} < {y};",
                        [f"constraint d {{ {x} > {y}; }}",
                         f"function int below(); return {x} < {y}; endfunction"])
        body = ["    o.d.constraint_mode(0);", "    repeat (20) begin",
                "      if (o.randomize()) ok++;", "      if (!o.below()) bad++;", "    end",
                "    o.d.constraint_mode(1);", "    o.c.constraint_mode(0);",
                "    repeat (20) begin", "      if (o.randomize()) ok++;",
                "      if (o.below()) bad++;", "    end"]
        expected = "40 0"
    lines += ["module top;", "  base o = new;", "  initial begin", "    int ok, bad;", *body,
              '    $display("%0d %0d", ok, bad);', "  end", "endmodule"]
    return lines, [expected]


def contradiction_source(kind, place):
    x, y = KINDS[kind][1], KINDS[kind][2]
    block = None if place == "with" else f"{x} > {y}; {y} > {x};"
    extra = ["function int go(); return randomize(); endfunction"]
    lines = classes(kind, block, extra)
    lines += ["class item extends base;", "endclass"]
    call = {"method": "o.go()", "handle": "o.randomize()", "base": "b.randomize()",
            "with": f"o.randomize() with {{ {x} > {y}; {y} > {x}; }}"}[place]
    lines += ["module top;", "  item o = new;", "  base b;", "  initial begin",
              "    int ok, kept;", "    b = o;", f"    o.{x} = 1;", f"    o.{y} = 1;",
              "    ok = " + call + ";", f"    kept = o.{x} == 1 && o.{y} == 1;",
              '    $display("%0d %0d", ok, kept);', "  end", "endmodule"]
    return lines, ["0 1"]


def header(name, description, extra):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class random",
            ":type: simulation", ":lrm: 1800-2023 18.5 18.6 18.7 18.8 18.9", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_randomize_matrix.py@{VERSION}", ":top_module: top", *extra, "*/",
            "// Generated by tools/gen_randomize_matrix.py; change the generator, not this file."]


def files():
    out = {}
    place_words = {"method": "in a method", "handle": "through its handle",
                   "base": "through a base class's handle", "with": "with the constraint inline"}

    def add(name, description, lines, expected, stderr=None):
        extra = [f":expected_stdout: @{name}.expected"]
        if stderr is not None:
            extra.append(f":expected_stderr: @{name}.stderr")
        text = header(name, description, extra) + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
        if stderr is not None:
            out[f"{name}.stderr"] = stderr(len(header(name, description, extra)), lines, name)

    for kind, form, place in itertools.product(KINDS, FORMS, PLACES):
        lines, expected = source(kind, form, place)
        add(f"{PREFIX}{kind}_{form}_{place}",
            f"randomize() meets a {form} constraint of {kind} variables {place_words[place]}",
            lines, expected)
    for kind, mode in itertools.product(KINDS, ("rand_mode", "constraint_mode")):
        lines, expected = mode_source(kind, mode)
        add(f"{PREFIX}{kind}_{mode}", f"randomize() follows {mode} of {kind} variables",
            lines, expected)
    for kind, place in itertools.product(KINDS, PLACES):
        lines, expected = contradiction_source(kind, place)

        def stderr(head, body, name, place=place):
            # Where randomize() is: in the method for that place.
            mark = "randomize();" if place == "method" else "ok = "
            row = next(i for i, l in enumerate(body, 1) if mark in l)
            column = (body[row - 1].index("randomize") + 1 if place == "method"
                      else body[row - 1].index("ok = ") + 6)
            blocks = "with {...}" if place == "with" else "base::c"
            return (f"{name}.sv:{head + row}:{column}: warning: randomize() cannot meet the "
                    f"constraints ({blocks}); it returns 0 and changes no variable "
                    "[kirima-randomize-failed]\n")
        add(f"{PREFIX}{kind}_contradiction_{place}",
            f"a contradiction gives 0 and changes no {kind} variable {place_words[place]}",
            lines, expected, stderr)
    hidden = ["class base;", "  rand bit [3:0] x;", "  rand bit [3:0] y;",
              "  constraint c { x < y; }", "endclass", "class item extends base;",
              "  constraint c { x > y; }", "endclass", "module top;", "  item o = new;",
              "  base b;", "  initial begin", "    int ok, bad;", "    b = o;",
              "    repeat (20) begin", "      if (o.randomize()) ok++;",
              "      if (!(o.x > o.y)) bad++;", "    end"]
    add(f"{PREFIX}hidden_block",
        "a block hidden by a derived class's block of the same name constrains nothing",
        hidden + ['    $display("%0d %0d", ok, bad);', "  end", "endmodule"], ["20 0"])
    off = hidden + ["    b.c.constraint_mode(0);", "    repeat (20) if (b.randomize()) ok++;",
                    "    if (o.c.constraint_mode() != 0) bad++;",
                    '    $display("%0d %0d", ok, bad);', "  end", "endmodule"]
    add(f"{PREFIX}hidden_block_mode",
        "constraint_mode through a base class's handle switches the hiding block too",
        off, ["40 0"])
    std_decls = {"vector": ["bit [3:0] x;", "bit [3:0] y;"],
                 "signed": ["bit signed [3:0] x;", "bit signed [3:0] y;"],
                 "struct": ["pair_t x;", "bit [3:0] y;"]}
    for kind, form in itertools.product(std_decls, FORMS):
        constraint, check = FORMS[form]
        constraint = constraint.replace("X", "x").replace("Y", "y")
        check = check.replace("X", "x").replace("Y", "y")
        lines = ["typedef struct packed { bit [1:0] hi; bit [1:0] lo; } pair_t;", "module top;",
                 *("  " + d for d in std_decls[kind]), "  initial begin", "    int ok, bad;",
                 "    repeat (20) begin",
                 f"      if (std::randomize(x, y) with {{ {constraint} }}) ok++;",
                 f"      if (!({check})) bad++;", "    end",
                 '    $display("%0d %0d", ok, bad);', "  end", "endmodule"]
        add(f"{PREFIX}std_{kind}_{form}",
            f"std::randomize meets a {form} constraint of {kind} variables", lines, ["20 0"])
    contradiction = ["module top;", "  bit [3:0] x, y;", "  initial begin", "    int ok;",
                     "    x = 1;", "    y = 1;", "    ok = std::randomize(x, y) with { x > y; y > x; };",
                     '    $display("%0d %0d", ok, x == 1 && y == 1);', "  end", "endmodule"]

    def std_stderr(head, body, name):
        row = next(i for i, l in enumerate(body, 1) if "ok = " in l)
        column = body[row - 1].index("ok = ") + 6
        return (f"{name}.sv:{head + row}:{column}: warning: std::randomize() cannot meet the "
                "constraints (with {...}); it returns 0 and changes no variable "
                "[kirima-randomize-failed]\n")
    add(f"{PREFIX}std_contradiction",
        "std::randomize gives 0 and changes nothing at a contradiction", contradiction, ["0 1"],
        std_stderr)
    enum_head = ["typedef enum bit [2:0] {RED = 1, GREEN = 4, BLUE = 6} color_t;",
                 "class base;", "  rand color_t c;", "  rand bit [3:0] n;", "endclass",
                 "class item extends base;", "endclass", "module top;", "  item o = new;",
                 "  base b;", "  color_t v;", "  initial begin", "    int ok, bad;", "    b = o;",
                 "    repeat (20) begin"]
    enum_calls = {"handle": ("o.randomize()", "o.c"), "base": ("b.randomize()", "o.c"),
                  "with": ("o.randomize() with { n < 5; }", "o.c"),
                  "std": ("std::randomize(v)", "v")}
    for place, (call, value) in enum_calls.items():
        lines = enum_head + [f"      if ({call}) ok++;",
                             f"      if (!({value} inside {{RED, GREEN, BLUE}})) bad++;", "    end",
                             '    $display("%0d %0d", ok, bad);', "  end", "endmodule"]
        add(f"{PREFIX}enum_{place}",
            f"a random enumeration takes its named values only, {place}", lines, ["20 0"])
    for place in PLACES:
        name = f"{PREFIX}contradiction_error_{place}"
        lines, _ = contradiction_source("vector", place)
        description = f"--randomize-fail=error ends the run at a contradiction {place_words[place]}"
        extra = [":args: --randomize-fail=error", f":expected_stdout: @{name}.expected",
                 ":expected_exit: 2", f":expected_stderr: @{name}.stderr"]
        head = header(name, description, extra)
        mark = "randomize();" if place == "method" else "ok = "
        row = next(i for i, l in enumerate(lines, 1) if mark in l)
        scope = "$unit" if place == "method" else "top"
        blocks = "with {...}" if place == "with" else "base::c"
        out[f"{name}.sv"] = "\n".join(head + lines) + "\n"
        out[f"{name}.expected"] = ""  # The run ends at the call.
        out[f"{name}.stderr"] = (f"{name}.sv:{len(head) + row}: error: randomize() cannot meet the "
                                 f"constraints ({blocks}) [kirima-randomize-failed] [{scope} @ 0ns]\n")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")
               if not p.name.startswith("randomize_receiver_")} if OUT.exists() else set()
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
