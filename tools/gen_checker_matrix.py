#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generates the tests of checkers (IEEE 1800-2023 clause 17).

A test is a body, the place of the instance and the way the arguments are
given. In every time step the design changes `a` before the clock in the same
procedure, and `b` with a nonblocking assignment, so that the sampled value, the
value in Active and the value in Reactive are three different things.

What a body prints comes from a model of these values, not from kirimasim:

* an always_ff reads the values of the end of the step before (17.5);
* an always_comb, a continuous assignment and an output argument see the values
  of the end of the design's part of the step, once for each step (17.7.3);
* a nonblocking assignment is seen from the next sample on;
* assertions behave as if they stood at the instance (17.3).
"""

import argparse
import random
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "checker_static_"
STEPS = 24

HEADER = """/*
:name: {name}
:description: {description}
:tags: proc
:type: simulation
:lrm: 1800-2023 {lrm}
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_checker_matrix.py@1
:top_module: top
:expected_stdout: @{name}.expected
*/
"""


class Step:
    """One time step: the values at its end, and whether the clock rises."""

    def __init__(self, time, a, b, rst, rises):
        self.time, self.a, self.b, self.rst, self.rises = time, a, b, rst, rises


def stimulus():
    """The statements of the design, and the steps they make."""
    rng = random.Random(17)
    a, b, rst = 0, 0, 1
    steps = [Step(0, a, b, rst, False)]
    lines = []
    for tick in range(STEPS):
        for rises in (True, False):
            wait = 5
            a = rng.randrange(4)
            b = rng.randrange(4)
            rst = int(rng.random() < 0.8)
            order = f"a = {a}; clk = {int(rises)}; b <= {b}; rst = {rst};"
            lines.append(f"    #{wait} {order}")
            steps.append(Step(steps[-1].time + wait, a, b, rst, rises))
    return lines, steps


LINES, TIMELINE = stimulus()


def ticks():
    """The steps in which the clock rises, each with the step before it."""
    return [(TIMELINE[i - 1], s) for i, s in enumerate(TIMELINE) if s.rises]


def changes(value):
    """The steps after which `value` differs, the first one with it."""
    last = None
    for step in TIMELINE:
        now = value(step)
        if now != last:
            yield step, now
        last = now


# --- Bodies: declarations, the text and a model of the output ----------------


def ff_sampled():
    q = 0
    for before, step in ticks():
        yield f"{step.time} {before.a} {before.b} {q}"
        q = before.a


def ff_reset():
    """The reset is in the event control, so its current value is read."""
    q = 0
    last = TIMELINE[0]
    for step in TIMELINE[1:]:
        if step.rises or (last.rst and not step.rst):
            yield f"{step.time} {step.rst} {last.a} {q}"
            q = last.a if step.rst else 3 - last.a
        last = step


def ff_call():
    for before, step in ticks():
        yield f"{step.time} {3 - before.a} {(before.a + before.b) % 4}"


def ff_array():
    mem, at = [0, 0, 0, 0], 0
    for before, step in ticks():
        yield f"{step.time} {at} {mem[at]} {mem[before.a]}"
        mem[at] = before.b
        at = (at + 1) % 4


def ff_struct():
    x, y = 0, [0, 0]
    for before, step in ticks():
        yield f"{step.time} {x} {y[0]} {y[1]}"
        x, y = before.a, [y[1], before.b]


def ff_loop():
    ones = [0, 0]
    for before, step in ticks():
        yield f"{step.time} {ones[0]} {ones[1]}"
        for bit in range(2):
            if before.a >> bit & 1:
                ones[bit] += 1


def ff_assert():
    for before, step in ticks():
        yield f"{step.time} {'equal' if before.a == before.b else f'{before.a} is not {before.b}'}"


def ff_deferred():
    for before, step in ticks():
        yield f"{step.time} {'equal' if before.a == before.b else 'different'}"


def latch():
    held = 0
    values = {}
    for step in TIMELINE:
        held = step.a if step.b & 1 else held
        values[step.time] = held
    for step, value in changes(lambda s: values[s.time]):
        yield f"{step.time} {value}"


def covergroup():
    """prev changes in Re-NBA, after every event of its step."""
    prev, seen = 0, set()
    for before, step in ticks():
        seen.add((step.a, prev))
        prev = before.a
    yield f"{len(seen)} of 16"


def comb():
    for step, (a, b) in changes(lambda s: (s.a, s.b)):
        yield f"{step.time} {a} {b} {a ^ b}"


def assign():
    for step, value in changes(lambda s: s.a & s.b):
        yield f"{step.time} {value}"


def output():
    """The module prints: the initial value first, then each new value."""
    yield "0 2"
    last = 2
    for before, step in ticks():
        if before.a != last:
            yield f"{step.time} {before.a}"
        last = before.a


def concurrent():
    """An attempt that `a` does not start passes at once (16.14.8)."""
    asked = False
    for before, step in ticks():
        if asked:
            yield f"{step.time} {'pass' if before.b & 1 else 'fail'}"
        asked = bool(before.a & 1)
        if not asked:
            yield f"{step.time} pass"


def concurrent_once():
    (now, _), (after, step) = ticks()[:2]
    yield f"{step.time} {'pass' if after.a != now.a else 'fail'}"


def deferred():
    for step, (a, b) in changes(lambda s: (s.a, s.b)):
        yield f"{step.time} {'equal' if a == b else 'different'}"


def triggered():
    """17.7.3: the end point is seen in Reactive, so in its own step."""
    q = 0
    pairs = ticks()
    for i, (before, step) in enumerate(pairs):
        yield f"{step.time} {q}"
        q = int(i > 0 and pairs[i - 1][0].a & 1 and before.b & 1)


def deferred_loop():
    """Each of the two reports once in a step, with the last values (16.4.1)."""
    for step, (a, b) in changes(lambda s: (s.a, s.b)):
        for bit in range(2):
            same = (a >> bit & 1) == (b >> bit & 1)
            yield f"{step.time} {'equal' if same else 'different'}"


def final():
    yield f"{len(ticks())} ticks, {sum(before.a for before, _ in ticks())}"


BODIES = {
    # name: (clauses, text, model, whether an output argument is needed)
    "ff": ("17.5, 17.7.3", """  bit [1:0] q;
  always_ff @clk begin
    q <= a;
    $display("%0d %0d %0d %0d", $time, a, b, q);
  end
""", ff_sampled),
    "ff_reset": ("17.5", """  bit [1:0] q;
  always_ff @(clk or negedge rst) begin
    if (rst) q <= a;
    else q <= ~a;
    $display("%0d %0d %0d %0d", $time, rst, a, q);
  end
""", ff_reset),
    "ff_call": ("17.5, 17.8", """  function automatic bit [1:0] flip(bit [1:0] v);
    return ~v;
  endfunction
  function automatic bit [1:0] sum(bit [1:0] x, bit [1:0] y);
    return x + y;
  endfunction
  always_ff @clk $display("%0d %0d %0d", $time, flip(a), sum(a, b));
""", ff_call),
    "ff_array": ("17.5", """  bit [1:0] mem[4];
  bit [1:0] at;
  always_ff @clk begin
    mem[at] <= b;
    at <= at + 2'd1;
    $display("%0d %0d %0d %0d", $time, at, mem[at], mem[a]);
  end
""", ff_array),
    "ff_struct": ("17.5", """  struct {bit [1:0] x; bit [1:0] y[2];} s;
  always_ff @clk begin
    s.x <= a;
    s.y[0] <= s.y[1];
    s.y[1] <= b;
    $display("%0d %0d %0d %0d", $time, s.x, s.y[0], s.y[1]);
  end
""", ff_struct),
    "ff_loop": ("17.5", """  int ones[2];
  always_ff @clk begin
    for (int i = 0; i < 2; i++)
      if (a[i]) ones[i] <= ones[i] + 1;
    $display("%0d %0d %0d", $time, ones[0], ones[1]);
  end
""", ff_loop),
    "ff_assert": ("17.5", """  always_ff @clk
    assert (a == b) $display("%0d equal", $time);
    else $display("%0d %0d is not %0d", $time, a, b);
""", ff_assert),
    "ff_deferred": ("16.4, 17.5", """  always_ff @clk
    assert #0 (a == b) $display("%0d equal", $time);
    else $display("%0d different", $time);
""", ff_deferred),
    "ff_concurrent": ("16.14.6, 17.5", """  always_ff @clk
    check: assert property ((a & 1) |=> (b & 1)) $display("%0d pass", $time);
      else $display("%0d fail", $time);
""", concurrent),
    "latch": ("17.5, 17.7.3", """  bit [1:0] held;
  always_latch if (b[0]) held = a;
  always_comb $display("%0d %0d", $time, held);
""", latch),
    "covergroup": ("17.6", """  bit [1:0] prev;
  always_ff @clk prev <= a;
  covergroup pairs @clk;
    option.per_instance = 1;
    pair: coverpoint {a, prev};
  endgroup
  pairs c = new;
  final $display("%0.0f of 16", c.get_inst_coverage() * 16 / 100);
""", covergroup),
    "comb": ("17.5, 17.7.3", """  bit [1:0] x;
  always_comb begin
    x = a ^ b;
    $display("%0d %0d %0d %0d", $time, a, b, x);
  end
""", comb),
    "assign": ("17.7.1, 17.7.3", """  bit [1:0] both;
  assign both = a & b;
  always_comb $display("%0d %0d", $time, both);
""", assign),
    "output": ("17.2, 17.3", """  always_ff @clk seen <= a;
""", output),
    "concurrent": ("17.2, 17.3", """  check: assert property (@clk (a & 1) |=> (b & 1)) $display("%0d pass", $time);
    else $display("%0d fail", $time);
""", concurrent),
    "concurrent_once": ("17.3, 17.5", """  initial
    check: assert property (@clk 1 ##1 a != $past(a)) $display("%0d pass", $time);
      else $display("%0d fail", $time);
""", concurrent_once),
    "deferred": ("16.4.3, 17.3", """  check: assert #0 (a == b) $display("%0d equal", $time);
    else $display("%0d different", $time);
""", deferred),
    "deferred_final": ("16.4.3, 17.3", """  check: assert final (a == b) $display("%0d equal", $time);
    else $display("%0d different", $time);
""", deferred),
    "triggered": ("17.7.3", """  sequence s;
    @clk a[0] ##1 b[0];
  endsequence
  bit q;
  always_ff @clk begin
    q <= s.triggered;
    $display("%0d %0d", $time, q);
  end
""", triggered),
    "final": ("17.5", """  int count, sum;
  always_ff @clk begin
    count <= count + 1;
    sum <= sum + a;
  end
  final $display("%0d ticks, %0d", count, sum);
""", final),
}

FORMALS = ("bit [1:0] a, bit [1:0] b, event clk, bit rst, "
           "output bit [1:0] seen = 2'd2")
ACTUALS = "a, b, posedge clk, rst, seen"
SIGNALS = """  bit clk, rst = 1;
  bit [1:0] a, b, seen;
"""


def checker(body, formals=FORMALS, name="watch"):
    text = BODIES[body][1]
    if body != "output":
        formals = formals.replace("output bit [1:0] seen = 2'd2", "output bit [1:0] seen")
    return f"checker {name}({formals});\n{text}endchecker\n"


def indent(text, by="  "):
    return "".join(by + line if line.strip() else line for line in text.splitlines(True))


def drive(body):
    shown = ('  always @(seen) $display("%0d %0d", $time, seen);\n'
             if body == "output" else "")
    return shown + "  initial begin\n" + "\n".join(LINES) + "\n    #1 $finish;\n  end\n"


# --- Places ------------------------------------------------------------------


def top(body, declared, before, item, extra=""):
    return f"{before}module top;\n{SIGNALS}{declared}{item}{extra}{drive(body)}endmodule\n"


PLACES = {
    "module": lambda b: top(b, "", checker(b), f"  watch w({ACTUALS});\n"),
    "inside": lambda b: top(b, indent(checker(b)), "", f"  watch w({ACTUALS});\n"),
    "child": lambda b: top(
        b, "", checker(b) + "module child(input bit [1:0] a, b, input bit clk, rst,\n"
        "             output bit [1:0] seen);\n"
        f"  watch w({ACTUALS});\nendmodule\n", "  child c(.*);\n"),
    "interface": lambda b: top(
        b, "", checker(b) + "interface bus(input bit [1:0] a, b, input bit clk, rst,\n"
        "              output bit [1:0] seen);\n"
        f"  watch w({ACTUALS});\nendinterface\n", "  bus i(.*);\n"),
    "program": lambda b: top(
        b, "", checker(b) + "program tb(input bit [1:0] a, b, input bit clk, rst,\n"
        "           output bit [1:0] seen);\n"
        f"  watch w({ACTUALS});\nendprogram\n", "  tb p(.*);\n"),
    "generate": lambda b: top(
        b, "", checker(b), "  for (genvar i = 0; i < 2; i++) begin : g\n"
        f"    if (i == 1) begin : h\n      watch w({ACTUALS});\n    end\n  end\n"),
    "array": lambda b: top(b, "", checker(b), f"  watch w[1]({ACTUALS});\n"),
    "package": lambda b: top(
        b, "  import p::*;\n", "package p;\n" + indent(checker(b)) + "endpackage\n",
        f"  watch w({ACTUALS});\n"),
    "nested": lambda b: top(
        b, "", checker(b) + f"checker outer({FORMALS.replace(' = 2' + chr(39) + 'd2', '')});\n"
        "  watch w(a, b, clk, rst, seen);\nendchecker\n", f"  outer o({ACTUALS});\n"),
    "bound": lambda b: top(
        b, "", checker(b) + "module child(input bit [1:0] a, b, input bit clk, rst,\n"
        "             output bit [1:0] seen);\nendmodule\n",
        f"  child c(.*);\n  bind child watch w({ACTUALS});\n"),
}

# What a checker in a procedure holds, other than its static assertions, is there
# in every step, whether the procedure reaches the instance or not (17.3).
UNREACHED = {
    "unreached": lambda b: top(
        b, "  bit never;\n", checker(b),
        f"  always @(posedge clk) if (never) watch w({ACTUALS});\n"),
    "unreached_loop": lambda b: top(
        b, "  int none;\n", checker(b), "  initial begin : around\n"
        f"    for (int i = 0; i < none; i++) begin : held\n      watch w({ACTUALS});\n"
        "    end\n  end\n"),
    "unreached_nested": lambda b: top(
        b, "  bit never;\n", checker(b) +
        f"checker outer({FORMALS.replace(' = 2' + chr(39) + 'd2', '')});\n"
        "  watch w(a, b, clk, rst, seen);\nendchecker\n",
        f"  always_comb if (never) outer o({ACTUALS});\n"),
}
STATIC = ("concurrent", "deferred", "deferred_final")

# Deferred assertions of a checker in a procedure (16.4.3, 17.3).
LOOP = "for (int i = 0; i < 2; i++)\n      watch w(a[i], b[i]);"
DEFERRED = {
    "deferred_loop": ("#0", "", LOOP),
    "deferred_final_loop": ("final", "", LOOP),
    "deferred_nested": (
        "#0", "checker outer(untyped x, untyped y);\n  watch w(x, y);\nendchecker\n",
        "begin\n      outer o0(a[0], b[0]);\n      outer o1(a[1], b[1]);\n    end"),
}


def deferred_test(name):
    when, around, statement = DEFERRED[name]
    before = (f"checker watch(untyped x, untyped y);\n  assert {when} (x == y)\n"
              '    $display("%0d equal", $time);\n'
              '    else $display("%0d different", $time);\nendchecker\n' + around)
    return top(name, "", before, f"  always_comb\n    {statement}\n")


# --- Ways to give the arguments ----------------------------------------------

STYLES = {
    # name: (formals, module declarations, actuals)
    "named": (FORMALS, "", ".seen(seen), .clk(posedge clk), .rst(rst), .b(b), .a(a)"),
    "untyped": ("untyped a, untyped b, untyped clk, untyped rst, output bit [1:0] seen", "",
                ACTUALS),
    "expression": (FORMALS, "  bit [3:0] wide;\n  assign wide = {b, a};\n",
                   "wide[1:0], wide >> 2, posedge clk, rst, seen"),
    "default": ("bit [1:0] a, bit [1:0] b, event clk = posedge top.clk, bit rst = 1'b1, "
                "output bit [1:0] seen", "", "a, b, , , seen"),
    "inferred": ("bit [1:0] a, bit [1:0] b, event clk = $inferred_clock, "
                 "bit off = $inferred_disable, output bit [1:0] seen",
                 "  default clocking @(posedge clk); endclocking\n"
                 "  default disable iff (1'b0);\n", ".a, .b, .seen"),
    "implicit": ("bit [1:0] a, bit [1:0] b, event tick = posedge top.clk, bit rst, "
                 "output bit [1:0] seen", "", ".*"),
}


def styled(body, style):
    formals, declared, actuals = STYLES[style]
    text = checker(body, formals)
    if style == "implicit":
        text = text.replace("@clk", "@tick")
    return top(body, "", text, declared + f"  watch w({actuals});\n")


def cases():
    for body, (lrm, _, model) in BODIES.items():
        expected = "".join(line + "\n" for line in model())
        for place, make in PLACES.items():
            yield (f"{body}_{place}", lrm, make(body),
                   f"{body.replace('_', ' ')} of a checker instantiated by: {place}", expected)
        for place, make in UNREACHED.items():
            if body not in STATIC:
                yield (f"{body}_{place}", lrm, make(body),
                       f"{body.replace('_', ' ')} of a checker whose instance in a procedure "
                       "is not reached", expected)
    for name in DEFERRED:
        yield (name, "16.4.1, 16.4.3, 17.3", deferred_test(name),
               "deferred assertions of checkers in an always_comb",
               "".join(line + "\n" for line in deferred_loop()))
    for body in ("ff", "concurrent", "comb"):
        lrm, _, model = BODIES[body]
        expected = "".join(line + "\n" for line in model())
        for style in STYLES:
            yield (f"{body}_arguments_{style}", f"{lrm}, 17.4", styled(body, style),
                   f"{body} of a checker whose arguments are given: {style}", expected)


def files():
    for name, lrm, text, description, expected in cases():
        name = PREFIX + name
        yield f"{name}.sv", HEADER.format(name=name, description=description, lrm=lrm) + text
        yield f"{name}.expected", expected


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    wanted = dict(files())
    stale = [p for p in OUT.glob(PREFIX + "*") if p.name not in wanted]
    bad = 0
    for name, text in sorted(wanted.items()):
        path = OUT / name
        if path.exists() and path.read_text(encoding="utf-8") == text:
            continue
        if args.check:
            print(f"out of date; run tools/gen_checker_matrix.py: {name}")
            bad = 1
        else:
            path.write_text(text, encoding="utf-8")
    for path in stale:
        if args.check:
            print(f"not made by tools/gen_checker_matrix.py: {path.name}")
            bad = 1
        else:
            path.unlink()
    return bad


if __name__ == "__main__":
    sys.exit(main())
