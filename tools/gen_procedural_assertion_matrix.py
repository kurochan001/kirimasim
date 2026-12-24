#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of concurrent assertions in procedures (IEEE 1800-2023
9.2.2.2.1, 16.14.6 and 16.14.6.1; P16 M3,
docs/notes/p16-m3-procedural-assertions-proposal.md) in tests/suite/proc/, and
the same assertions in a checker that the procedure instantiates (17.3).

  tools/gen_procedural_assertion_matrix.py           # writes the files
  tools/gen_procedural_assertion_matrix.py --check   # exit 1 if a file differs

Each cell is one procedure and one way to name the operands: fixed bits, or
bits chosen by an automatic variable, a const cast or a loop. A step of the
trace sets the data, then raises and lowers the clock, each at a time of its
own.

The oracle finds when each procedure reaches its assertion, and with which
values. An instance reached in the time step of a clock event starts there,
any other at the next clock event (16.14.6). What an attempt gives comes from
tools/sva_oracle.py, one run for each value that an instance keeps.
"""
import argparse
import random
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sva_oracle  # noqa: E402

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "sva_procedure_"
# A static assertion of a checker in a procedure is as if it stood there (17.3):
# the same steps and the same output as the test of PREFIX with this name.
CHECKER = "checker_procedure_"
VERSION = 1
STEPS = 40

# name: (what stands before the assertion, its written clock, whether the
# scope has a default clocking).
PROCEDURES = {
    "always": ("always @(posedge clk) if (en)", None, False),
    "always_ff": ("always_ff @(posedge clk) if (en)", None, False),
    "iff": ("always @(posedge clk iff en)", None, False),
    "case": ("always @(posedge clk) case (sel) 1, 2:", None, False),
    "initial": ("initial forever @(posedge clk) if (en)", "posedge clk", False),
    "initial_default": ("initial forever @(posedge clk) if (en) #0", None, True),
    "other_edge": ("always @(negedge clk) if (en)", "posedge clk", False),
    "change": ("always @(a or b) if (en)", None, True),
    "comb": ("always_comb", "posedge clk", False),
    "latch": ("always_latch if (en)", "posedge clk", False),
    "fork": ("always @(posedge clk) fork if (en)", "posedge clk", False),
    # The program runs after the Observed region of the clock event.
    "program": ("initial forever @(posedge clk) if (en)", "posedge clk", False),
}
# The clock that a checker with a checker inside gets, where the assertion
# writes none.
NESTED_CLOCKS = {name: "posedge clk" for name in PROCEDURES} | {"iff": "posedge clk iff en"}
# name: (declaration or loop, the two operands, the value kept or None).
OPERANDS = {
    "fixed": ("", "a[1]", "b[1]", None),
    "loop": ("for (int i = 0; i < 4; i++)", "a[i]", "b[i]", "i"),
    "loop_const": ("for (n = 0; n < 4; n++)", "a[const'(n)]", "b[const'(n)]", "const'(n)"),
    "foreach": ("foreach (a[i])", "a[i]", "b[i]", "i"),
    "local": ("automatic bit [1:0] m = sel;", "a[1:0] == m", "b[1:0] != m", "m"),
}
PROPERTIES = {
    "bool": ("{x}", "(weak (b 0))", False),
    "next": ("{x} |=> {y}", "(novl (b 0) (weak (b 1)))", False),
    "delay": ("{x} ##1 {y}", "(weak (delay 1 1 (b 0) (b 1)))", False),
    "past": ("{x} |-> $past({y})", "(ovl (b 0) (weak (b 1)))", True),
}


def bit(value, i):
    return bool(value >> i & 1)


def operand_values(operands, step, kept):
    a, b = step["a"], step["b"]
    if operands == "local":
        return (a & 3) == kept, (b & 3) != kept
    return bit(a, 1 if kept is None else kept), bit(b, 1 if kept is None else kept)


def reads_of(operands, prop, step):
    """What the longest static prefixes in the assertion name (11.5.3), its
    disable condition included, as all that the block reads (9.2.2.2.1)."""
    a, b = step["a"], step["b"]
    if operands == "fixed":
        a, b = bit(a, 1), bit(b, 1)
    elif operands == "local":
        a, b = (a & 3, step["sel"]), b & 3
    return (a, step["r"]) if prop == "bool" else (a, b, step["r"])


def instances(procedure, operands, prop, steps):
    """(step whose clock event starts it, value kept), in the order queued."""
    kept = {"fixed": [None], "loop": range(4), "loop_const": range(4), "foreach": [3, 2, 1, 0]}
    zero = {"a": 0, "b": 0, "sel": 0, "en": False, "r": False}
    out = []

    def reach(start, at):
        for value in kept.get(operands, [at["sel"]]):
            out.append((start, value))

    if procedure == "comb":
        reach(0, zero)  # At time 0 (9.2.2.2).
    for k, now in enumerate(steps):
        old = steps[k - 1] if k else zero
        changed = reads_of(operands, prop, now) != reads_of(operands, prop, old)
        if procedure == "comb":
            reached = changed
        elif procedure == "latch":
            reached = now["en"] and (changed or not old["en"])
        elif procedure == "change":
            reached = now["en"] and (now["a"], now["b"]) != (old["a"], old["b"])
        elif procedure == "case":
            reached = now["sel"] in (1, 2)
        else:
            reached = now["en"]
        if reached:
            reach(k + 1 if procedure == "other_edge" else k, now)
    return [(start, value) for start, value in out if start < len(steps)]


def lines_of(procedure, operands, prop, steps, disabled, cover):
    _, program, past = PROPERTIES[prop]
    ticks = [k for k, step in enumerate(steps) if procedure != "iff" or step["en"]]
    queued = instances(procedure, operands, prop, steps)
    results = {}
    for value in {value for _, value in queued}:
        trace, before = [], False
        for k in ticks:
            x, y = operand_values(operands, steps[k], value)
            if past and k == ticks[0]:
                before = operand_values(operands, {"a": 0, "b": 0}, value)[1]
            trace.append([x, before if past else y])
            before = y
        for r in sva_oracle.evaluate(program, trace, [k in disabled for k in ticks]):
            results[ticks[r["start"]], value] = (ticks[r["tick"]] if r["tick"] is not None else None,
                                                 r["outcome"])
    lines = []
    for order, (start, value) in enumerate(queued):
        tick, outcome = results[start, value]
        if outcome not in ("pass", "vacuous", "fail") or (cover and outcome != "pass"):
            continue
        word = "fail" if outcome == "fail" else "pass"
        lines.append((tick, order, f"{tick} {word}" + ("" if value is None else f" {value}")))
    return "".join(line + "\n" for _, _, line in sorted(lines))


def in_checker(assertion, actuals, how, clock, disable):
    """The checker with the assertion, and the statement that instantiates it.

    The clock and the disable condition are actual arguments, or the defaults
    $inferred_clock and $inferred_disable (16.14.7, 17.4)."""
    formals = [f"untyped {name}" for name in actuals]
    formals += ["event tick = $inferred_clock", "untyped off = $inferred_disable"]
    given = list(actuals.values())
    if clock:
        given.append(f".tick({clock})")
    if disable:
        given.append(".off(r)")
    text = [f"checker watch({', '.join(formals)});", *("  " + line for line in assertion),
            "endchecker"]
    if how == "nested":
        names = [*actuals, "tick", "off"]
        text += [f"checker outer({', '.join(formals)});", f"  watch w({', '.join(names)});",
                 "endchecker"]
    positional = [x for x in given if not x.startswith(".")]
    named = [x for x in given if x.startswith(".")]
    if named:
        positional = [f".{name}({x})" for name, x in actuals.items()]
    return text, [f"{'outer' if how == 'nested' else 'watch'} c({', '.join(positional + named)});"]


def test(procedure, operands, prop, disable=False, cover=False, how=None):
    name = PREFIX + procedure + "_" + operands + "_" + prop
    name += "_disable" if disable else "_cover" if cover else ""
    rng = random.Random(zlib.crc32(name.encode()))
    steps, now = [], {"a": 0, "b": 0, "sel": 0, "en": False}
    for _ in range(STEPS):
        new = {"a": rng.randrange(16), "b": rng.randrange(16), "sel": rng.randrange(4),
               "en": rng.random() < 0.6}
        now = {v: new[v] if rng.random() < 0.7 else now[v] for v in new}
        steps.append(now)
    disabled = set(rng.sample(range(2, STEPS), 4)) if disable else set()
    steps = [step | {"r": k in disabled} for k, step in enumerate(steps)]
    expected = lines_of(procedure, operands, prop, steps, disabled, cover)
    assert len(expected.splitlines()) > 1, name

    before, clock, default = PROCEDURES[procedure]
    around, x, y, value = OPERANDS[operands]
    checkers = []
    if how:
        name = CHECKER + name.removeprefix(PREFIX) + ("" if how == "args" else "_" + how)
        actuals = {"x": x, "y": y, "t": "t"}
        # An implicit sensitivity has no name for a default disable iff.
        given = disable and (procedure in ("comb", "latch") or how == "nested")
        written, clock = clock or (how == "nested" and NESTED_CLOCKS.get(procedure)), "tick"
        # An action of a checker cannot name an automatic variable (17.3).
        x, y, value = "x", "y", None
        expected = "".join(" ".join(line.split()[:2]) + "\n" for line in expected.splitlines())
    body = PROPERTIES[prop][0].format(x=x, y=y)
    if disable:
        body = f"disable iff ({'off' if how else 'r'}) {body}"
    body = f"@({clock}) {body}" if clock else body
    shown = f', {value}' if value else ""
    form = "%0d {}" + (" %0d" if value else "")
    actions = [f'$display("{form.format("pass")}", t{shown});']
    if not cover:
        actions.append(f'else $display("{form.format("fail")}", t{shown});')
    label = "check: " if operands == "fixed" else ""
    directive = "cover" if cover else "assume" if prop == "delay" else "assert"
    lines = [f"{label}{directive} property ({body})", *("  " + line for line in actions)]
    if how:
        checkers, lines = in_checker(lines, actuals, how, written, given)
    if around:
        lines = [around, *("  " + line for line in lines)]
        if operands == "local":
            lines = ["begin", *("  " + line for line in lines), "end"]
    if procedure == "case":
        lines += ["default: ;", "endcase"]
    elif procedure == "fork":
        lines += ["join_none"]
    lines = [before, *("  " + line for line in lines)]
    if default:
        lines.insert(0, "default clocking @(posedge clk); endclocking")
    if how and disable and not given:
        lines.insert(0, "default disable iff (r);")
    run = [f"#4 t = {k}; r = {int(k in disabled)}; "
           f"{{a, b, sel, en}} = 11'b{s['a']:04b}_{s['b']:04b}_{s['sel']:02b}_{int(s['en'])}; "
           "#3 clk = 1; #3 clk = 0;" for k, s in enumerate(steps)]
    signals = ["bit clk, en, r;", "bit [3:0] a, b;", "bit [1:0] sel;", "int t, n;"]
    if procedure == "program":
        design = ["package data;", *("  " + line for line in signals), "endpackage",
                  "program checks;", "  import data::*;", *("  " + line for line in lines),
                  "endprogram", "module top;", "  import data::*;", "  checks i();"]
    else:
        design = ["module top;", *("  " + line for line in [*signals, *lines])]
    design = checkers + design
    held = f" of a checker ({how})" if how else ""
    header = ["/*", f":name: {name}",
              f":description: an assertion{held} in a procedure, form {procedure}, "
              f"operands {operands}, against a model of the queue and the Annex F oracle",
              ":tags: proc assert", ":type: simulation",
              f":lrm: 1800-2023 9.2.2.2.1 16.14.6 16.14.6.1{' 17.3' if how else ''}",
              ":oracle: spec", ":spec_check: ai",
              ":fourstate: no", ":nondeterministic: no",
              f":generator: gen_procedural_assertion_matrix.py@{VERSION}", ":top_module: top",
              f":expected_stdout: @{name}.expected", "*/"]
    design += ["  initial begin", *("    " + line for line in run), "    $finish;", "  end",
               "endmodule"]
    return {name + ".sv": "\n".join(header + design) + "\n", name + ".expected": expected}


def files():
    out = {}
    for procedure in PROCEDURES:
        for prop in PROPERTIES:
            out |= test(procedure, "fixed", prop)
        out |= test(procedure, "fixed", "next", disable=True)
        out |= test(procedure, "fixed", "delay", cover=True)
        for operands in ("loop", "loop_const", "foreach", "local"):
            out |= test(procedure, operands, "next")
    for operands in ("loop", "loop_const", "foreach", "local"):
        for prop in ("bool", "delay", "past"):
            out |= test("always", operands, prop)
        out |= test("always", operands, "delay", cover=True)
    # Checkers cannot be instantiated in a fork (17.3).
    for procedure in (name for name in PROCEDURES if name != "fork"):
        for prop in PROPERTIES:
            out |= test(procedure, "fixed", prop, how="args")
        out |= test(procedure, "fixed", "next", disable=True, how="args")
        out |= test(procedure, "fixed", "delay", cover=True, how="args")
        for operands in ("loop", "loop_const", "foreach", "local"):
            out |= test(procedure, operands, "next", how="args")
        out |= test(procedure, "fixed", "next", how="nested")
        out |= test(procedure, "fixed", "next", disable=True, how="nested")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    written = files()
    stale = {p.name for prefix in (PREFIX, CHECKER) for p in OUT.glob(prefix + "*")}
    stale -= written.keys()
    for name, text in written.items():
        path = OUT / name
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            stale.add(name)
            if not args.check:
                path.write_text(text, encoding="utf-8")
    if args.check:
        for name in sorted(stale):
            print("out of date; run tools/gen_procedural_assertion_matrix.py:", name, file=sys.stderr)
        return 1 if stale else 0
    for name in stale - written.keys():
        (OUT / name).unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
