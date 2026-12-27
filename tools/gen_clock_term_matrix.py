#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate clocks that are no signal of their own (9.4.2, 14.3, 16.5).

Axes: the term of the clocking event (an edge of an expression, of an element,
of a call; a change of a sum, a string; a named event, also one of an array,
with iff or in a list; the end points of a sequence) x what it clocks (a
property, one of two ticks, one that reads its past, a default clocking, a
clocking block with an input, expect, a formal argument, a checker) x the scope
(module, instance, interface, generate). One thing changes at each step, and
the data right after it, so each tick samples what the step before left. The
expected values come from a model of the steps, not from a run.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
VERSION = 1
PREFIX = "clock_term_"

# The steps: what changes, one name each; the data after each step.
STEPS = "a b e a w t b a e n b e a w a b e t w a b n a e b w a t a b".split()
DATA = [int(c) for c in "101100111010011011000111010110"]


def steps():
    """Yields (time, name, state before, state after, sampled data)."""
    state = {"a": 0, "b": 0, "w": 0, "n": 1, "t": 0, "data": 0}
    for k, name in enumerate(STEPS):
        after = dict(state)
        if name != "e":
            after[name] = 1 - state[name]
        after["data"] = DATA[k]
        yield 10 * (k + 1), name, state, after, state["data"]
        state = after


def rises(value):
    return lambda name, old, new: not value(old) and value(new)


def falls(value):
    return lambda name, old, new: value(old) and not value(new)


def changes(value):
    return lambda name, old, new: value(old) != value(new)


def both(s):
    return bool(s["a"] and s["b"])


def fires(name, old, new):
    return name == "e"


def ends():
    """The end points of `@(posedge a) 1 ##1 b`: b at each rise but the first."""
    seen = []

    def tick(name, old, new):
        if name != "a" or not new["a"]:
            return False
        seen.append(old["b"])
        return len(seen) > 1 and bool(old["b"])
    return tick


# tag: (the term, its model, whether it can be an actual argument)
TERMS = {
    "and_rise": ("posedge (a & b)", lambda: rises(both), True),
    "or_fall": ("negedge (a | b)", lambda: falls(lambda s: s["a"] or s["b"]), True),
    "xor_edge": ("edge (a ^ b)", lambda: changes(lambda s: s["a"] ^ s["b"]), True),
    "sum": ("a + b", lambda: changes(lambda s: s["a"] + s["b"]), True),
    "element": ("posedge w[1]", lambda: rises(lambda s: s["w"]), True),
    "call": ("posedge all(a, b)", lambda: rises(both), True),
    "real": ("negedge (level > 0.5)", lambda: falls(lambda s: s["w"]), True),
    "text": ("text", lambda: changes(lambda s: s["t"]), True),
    "event_element": ("evs[1]", lambda: fires, True),
    "event_iff": ("ev iff en", lambda: lambda name, old, new: name == "e" and new["n"], False),
    "event_or": ("ev or posedge a", lambda: lambda name, old, new: name == "e" or
                 rises(lambda s: s["a"])(name, old, new), False),
    "expression_iff": ("posedge (a ^ b) iff en", lambda: lambda name, old, new:
                       rises(lambda s: s["a"] ^ s["b"])(name, old, new) and new["n"], False),
    "sequence": ("ends", ends, True),
    "sequence_or": ("ends or evs[1]", lambda: (lambda end: lambda name, old, new:
                    end(name, old, new) or name == "e")(ends()), False),
}

HIT = '$write(" %0t", $time);'


def past(ticks):
    before = 0
    for time, data in ticks:
        if before:
            yield str(time)
        before = data


# tag: (declarations, what follows the label on the line; given the ticks)
USERS = {
    "property": ("  p: cover property (@(TERM) data) HIT\n",
                 lambda ticks: [str(t) for t, d in ticks if d]),
    "two_ticks": ("  p: cover property (@(TERM) 1 ##1 data) HIT\n",
                  lambda ticks: [str(t) for t, d in ticks[1:] if d]),
    "past": ("  p: cover property (@(TERM) $past(data)) HIT\n", lambda ticks: list(past(ticks))),
    "default": ("  default clocking @(TERM); endclocking\n  p: cover property (data) HIT\n",
                lambda ticks: [str(t) for t, d in ticks if d]),
    "block": ("  clocking cb @(TERM); input data; endclocking\n"
              '  always @(cb) $write(" %0t:%b", $time, cb.data);\n',
              lambda ticks: [f"{t}:{d}" for t, d in ticks]),
    "expect": ("  initial forever expect (@(TERM) data) $write(\" %0t:P\", $time);\n"
               '    else $write(" %0t:F", $time);\n',
               lambda ticks: [f"{t}:{'FP'[d]}" for t, d in ticks]),
    "formal": ("  property clocked(event c, logic v); @(c) v; endproperty\n"
               "  p: cover property (clocked(TERM, data)) HIT\n",
               lambda ticks: [str(t) for t, d in ticks if d]),
    "checker": ("  watcher w0(TERM, data);\n", lambda ticks: [str(t) for t, d in ticks if d]),
}
SCOPES = ("module", "instance", "interface", "generate")


def test(term, user, scope):
    text, model, _ = TERMS[term]
    declared, expect = USERS[user]
    tick = model()
    ticks = [(time, data) for time, name, old, new, data in steps() if tick(name, old, new)]
    name = f"{PREFIX}{term}_{user}"
    body = ("  logic a = 0, b = 0, en = 1, data = 0, w[2];\n  real level = 0.0;\n"
            '  string text = "0";\n  event ev, evs[2];\n'
            "  function automatic logic all(logic x, y); return x & y; endfunction\n"
            "  sequence ends; @(posedge a) 1 ##1 b; endsequence\n"
            + declared.replace("TERM", text).replace("HIT", HIT))
    path = {"module": "", "instance": "i.", "interface": "i.", "generate": "g."}[scope]
    # What each step changes; `@` stands for the path of the scope.
    act = {"a": "@a = !@a;", "b": "@b = !@b;", "n": "@en = !@en;", "e": "-> @ev; -> @evs[1];",
           "w": "@w[1] = !@w[1]; @level = 1.0 - @level;", "t": '@text = {@text, "."};'}
    drive = ["  initial begin", f"    {path}w[1] = 0;"]
    drive += [f"    #10 {act[n].replace('@', path)} {path}data = {DATA[k]};"
              for k, n in enumerate(STEPS)]
    drive += ["    #1 $display;", "    $finish;", "  end"]
    lines = ["/*", f":name: {name}", ":description: a clock that is no signal of its own, "
             "of the kind and for the use that the name says", ":tags: proc assertion",
             ":type: simulation", ":lrm: 1800-2023 9.4.2 14.3 16.5 16.13.6", ":oracle: spec",
             ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
             f":generator: gen_clock_term_matrix.py@{VERSION}", ":top_module: top",
             f":expected_stdout: @{name}.expected", "*/",
             "// Generated by tools/gen_clock_term_matrix.py; edit the generator.",
             "`timescale 1ns/1ns"]
    if user == "checker":
        lines += ["checker watcher(event c, logic v);",
                  f"  p: cover property (@c v) {HIT}", "endchecker"]
    if scope in ("instance", "interface"):
        kind = "module" if scope == "instance" else "interface"
        lines += [f"{kind} part;", body.rstrip("\n"), f"end{kind}", "module top;", "  part i();"]
    elif scope == "generate":
        lines += ["module top;", "  if (1) begin : g", body.rstrip("\n"), "  end"]
    else:
        lines += ["module top;", body.rstrip("\n")]
    lines += drive + ["endmodule"]
    return {name + ".sv": "\n".join(lines) + "\n",
            name + ".expected": "".join(" " + item for item in expect(ticks)) + "\n"}


def designs():
    for i, term in enumerate(TERMS):
        for j, user in enumerate(USERS):
            if user in ("formal", "checker") and not TERMS[term][2]:
                continue
            yield test(term, user, SCOPES[(i + j) % len(SCOPES)])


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
            print(f"{name}: run tools/gen_clock_term_matrix.py", file=sys.stderr)
        return int(bool(bad))
    for name in stale:
        (OUT / name).unlink()
    for name, text in files.items():
        (OUT / name).write_text(text, encoding="utf-8")
    print(f"{len(files) // 2} designs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
