#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of the clocks of concurrent properties (IEEE 1800-2023
9.4.2, 14.3, 14.13, 14.14, 16.5, 16.9.3, 16.9.4 and 16.16; P16 M1,
docs/notes/p16-m1-property-clocks-proposal.md) in tests/suite/proc/.

  tools/gen_sva_clock_matrix.py           # writes the files
  tools/gen_sva_clock_matrix.py --check   # exit 1 if a file differs

Each cell is one form of the clock and one property, in a module, an
interface or a generate block. The trace changes one clock signal or triggers
the event at each step, so that no clock occurs twice at one time (16.5.2
leaves that to the user). At the same time the data get new values by
nonblocking assignments, so that a property which read the new values would
differ from one which reads the Preponed samples (16.5.1), and the gate gets
a new value before the clock signal changes, so that a condition of the clock
which read the sample would differ from one which reads the value now
(9.4.2.3).

The steps at which the clock occurs are computed here from 9.4.2 and Table
9-2. What the property gives at these ticks comes from tools/sva_oracle.py.
"""
import argparse
import random
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sva_oracle  # noqa: E402

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "sva_clock_"
VERSION = 1
STEPS = 60


def pos(old, new):  # Table 9-2
    return old != new and (old == "0" or new == "1")


def neg(old, new):
    return old != new and (old == "1" or new == "0")


def both(old, new):
    return pos(old, new) or neg(old, new)


# Each form: the clock as the property writes it (None: it writes none), what
# is declared for it, the signals it depends on, and whether it occurs when
# signal s goes from `old` to `new` with the gate `en`.
BLOCK = "clocking cb @({}); input a, b, c; endclocking"
FORMS = {
    "posedge": ("posedge clk", "", ["clk"], lambda s, old, new, en: pos(old, new)),
    "negedge": ("negedge clk", "", ["clk"], lambda s, old, new, en: neg(old, new)),
    "edge": ("edge clk", "", ["clk"], lambda s, old, new, en: both(old, new)),
    "change": ("clk", "", ["clk"], lambda s, old, new, en: True),
    "vector": ("vec", "", ["vec"], lambda s, old, new, en: True),
    # An edge of a vector is one of its least significant bit (9.4.2).
    "vector_negedge": ("negedge vec", "", ["vec"], lambda s, old, new, en: neg(old[1], new[1])),
    "bit": ("posedge vec[1]", "", ["vec"], lambda s, old, new, en: pos(old[0], new[0])),
    "iff": ("posedge clk iff en", "", ["clk"], lambda s, old, new, en: pos(old, new) and en),
    "change_iff": ("clk iff !en", "", ["clk"], lambda s, old, new, en: not en),
    "either": ("posedge clk or negedge clk2", "", ["clk", "clk2"],
               lambda s, old, new, en: pos(old, new) if s == "clk" else neg(old, new)),
    "either_iff": ("negedge clk iff en, clk2", "", ["clk", "clk2"],
                   lambda s, old, new, en: neg(old, new) and en if s == "clk" else True),
    "event": ("e", "", ["e"], lambda s, old, new, en: True),
    "block": ("cb", BLOCK.format("negedge clk"), ["clk"],
              lambda s, old, new, en: neg(old, new)),
    "block_iff": ("cb", BLOCK.format("posedge clk iff en or posedge clk2"), ["clk", "clk2"],
                  lambda s, old, new, en: pos(old, new) and (en or s == "clk2")),
    "default": (None, "default " + BLOCK.format("edge clk"), ["clk"],
                lambda s, old, new, en: both(old, new)),
    "argument": ("ck", "", ["clk"], lambda s, old, new, en: neg(old, new)),
}
# The same with operands that the block samples (16.18): on the block's
# event, on a default clock that is a plain posedge, on that edge itself, and
# in a property that the block declares.
SAMPLED = {
    "clockvar": ("cb", FORMS["block"][1], ["clk"], FORMS["block"][3]),
    "clockvar_default": (None, "default " + BLOCK.format("posedge clk"), ["clk"],
                         FORMS["posedge"][3]),
    "clockvar_edge": ("posedge clk", BLOCK.format("posedge clk"), ["clk"], FORMS["posedge"][3]),
    "clockvar_inside": (None, BLOCK.format("negedge clk"), ["clk"], FORMS["block"][3]),
}

# The global clocking as the clock (14.14), and as the clock of the past
# functions (16.9.4) in a property on another clock. A second pair says when
# the global clock occurs.
GLOBAL = "global clocking @({}); endclocking"
GLOBALS = {
    "global": (("$global_clock", GLOBAL.format("edge clk"), ["clk"], FORMS["edge"][3]),
               FORMS["edge"][3], "clk"),
    "global_other": (("posedge clk", GLOBAL.format("clk2"), ["clk", "clk2"],
                      lambda s, old, new, en: s == "clk" and pos(old, new)),
                     lambda s, old, new, en: True, "clk2"),
}


def past(col):
    return lambda ticks, gates: [t > 0 and ticks[t - 1][col] for t in range(len(ticks))]


def rose(col):
    return lambda ticks, gates: [ticks[t][col] and not (t > 0 and ticks[t - 1][col])
                                 for t in range(len(ticks))]


def gated(col):
    """$past(e, 1, gate): the sample at the latest earlier tick with the gate."""
    def column(ticks, gates):
        out, held = [], False
        for tick, gate in zip(ticks, gates):
            out.append(held)
            held = tick[col] if gate else held
        return out
    return column


# name: (SystemVerilog, program, column 3 when it reads one).
PROPERTIES = {
    "bool": ("{a}", "(weak (b 0))", None),
    "delay": ("{a} ##1 {b}", "(weak (delay 1 1 (b 0) (b 1)))", None),
    "next": ("{a} |=> {b} || {c}", "(novl (b 0) (weak (b 3)))",
             lambda ticks, gates: [t[1] or t[2] for t in ticks]),
    "past": ("{a} |-> $past({b})", "(ovl (b 0) (weak (b 3)))", past(1)),
    "rose": ("$rose({a}) |-> {c}", "(ovl (b 3) (weak (b 2)))", rose(0)),
    "gated": ("{a} |-> $past({b}, 1, en)", "(ovl (b 0) (weak (b 3)))", gated(1)),
}
# The past functions of the global clocking: the function and what it says of
# the value now and the value at the last global tick before this time.
PAST_GCLK = {
    "past_gclk": lambda now, before: before,
    "rose_gclk": lambda now, before: now and not before,
    "fell_gclk": lambda now, before: before and not now,
    "stable_gclk": lambda now, before: now == before,
    "changed_gclk": lambda now, before: now != before,
}
CONTAINERS = ["module", "interface", "generate"]


def trace_of(name, signals):
    """The steps: (signal, its new value, gate, data after the step)."""
    rng = random.Random(zlib.crc32(name.encode()))
    now = {"clk": "0", "clk2": "0", "vec": "00", "e": ""}
    steps = []
    for _ in range(STEPS):
        signal = rng.choice(signals) if rng.random() < 0.9 else rng.choice(sorted(now))
        old = now[signal]
        if signal == "vec":
            new = rng.choice([v for v in ("00", "01", "10", "11", "0x", "z1") if v != old])
        elif signal == "e":
            new = ""
        else:
            new = rng.choice([v for v in "0011x" if v != old])
        now[signal] = new
        steps.append((signal, old, new, rng.random() < 0.6, [rng.random() < 0.55 for _ in "abc"]))
    return steps


def lines_of(program, column, steps, occurs, disabled, globals_=None):
    sample, ticks, gates, at = [False] * 3, [], [], []
    before = [False] * 3  # At the last global tick.
    for k, (signal, old, new, en, data) in enumerate(steps):
        if occurs(k):
            ticks.append(list(sample) + ([globals_[1](sample[1], before[1])] if globals_ else []))
            gates.append(en)
            at.append(k)
        if globals_ and globals_[0](k):
            before = sample
        sample = data
    if column:
        for tick, value in zip(ticks, column([list(t) for t in ticks], gates)):
            tick.append(value)
    results = sva_oracle.evaluate(program, ticks, [k in disabled for k in at])
    lines = sorted((r["tick"], r["start"], "fail" if r["outcome"] == "fail" else "pass")
                   for r in results if r["outcome"] in ("pass", "vacuous", "fail"))
    return "".join(f"{at[tick]} {word}\n" for tick, _, word in lines)


def test(form, spec, prop, container, disable, global_on=None):
    clock, declared, signals, occurs_on = spec
    if prop in PAST_GCLK:
        text, program, column = f"{{a}} |-> ${prop}({{b}})", PROPERTIES["past"][1], None
    else:
        text, program, column = PROPERTIES[prop]
    name = PREFIX + form + "_" + prop + ("" if container == "module" else "_" + container)
    name += "_disable" if disable else ""
    steps = trace_of(name, signals)
    ticks = [k for k, (s, old, new, en, _) in enumerate(steps)
             if s in signals and occurs_on(s, old, new, en)]
    disabled = set(random.Random(name).sample(ticks[2:], 3)) if disable else set()
    globals_ = None
    if prop in PAST_GCLK:
        occurs, signal = global_on
        globals_ = ({k for k, (s, old, new, en, _) in enumerate(steps)
                     if s == signal and occurs(s, old, new, en)}.__contains__, PAST_GCLK[prop])
    expected = lines_of(program, column, steps, set(ticks).__contains__, disabled, globals_)

    inside = form == "clockvar_inside"
    prefix = "cb." if form.startswith("clockvar") and not inside else ""
    body = text.format(**{v: prefix + v for v in "abc"})
    guard = "disable iff (r) " if disable else ""
    before = []
    if inside:
        before = [declared.replace("endclocking", f"property p; {body}; endproperty endclocking")]
        used = f"{guard}cb.p"
    else:
        before = [declared] if declared else []
        used = f"{guard}{body}" if clock is None else f"@({clock}) {guard}{body}"
        if form == "argument":
            before.append(f"property p(event ck); {used}; endproperty")
            used = "p(negedge clk)"
    check = [*before, f'check: assert property ({used}) $display("%0d pass", t);',
             '  else $display("%0d fail", t);']
    if container == "generate":
        check = ["if (1) begin : g", *("  " + line for line in check), "end"]
    changes = {"clk": "clk = {};", "clk2": "clk2 = {};", "vec": "vec = {};", "e": "-> e;"}
    run = []
    for k, (signal, _, new, en, data) in enumerate(steps):
        value = f"{len(new)}'b{new}"
        bits = "".join("1" if v else "0" for v in data)
        run.append(f"#10 t = {k}; r = {int(k in disabled)}; en = {int(en)}; "
                   f"{{a, b, c}} <= 3'b{bits}; {changes[signal].format(value)}")
    header = ["/*", f":name: {name}",
              f":description: the clock of a property, form {form}, in {container} scope, against "
              "the Annex F oracle", ":tags: proc assert", ":type: simulation",
              ":lrm: 1800-2023 9.4.2 14.13 14.14 16.5 16.9.3 16.9.4 16.16", ":oracle: spec", ":spec_check: ai",
              ":fourstate: yes", ":nondeterministic: no",
              f":generator: gen_sva_clock_matrix.py@{VERSION}", ":top_module: top",
              f":expected_stdout: @{name}.expected", "*/"]
    scope = "interface checks;" if container == "interface" else "module top;"
    design = [scope, "  logic clk = 0, clk2 = 0;", "  logic [1:0] vec = 0;", "  event e;",
              "  bit a, b, c, en, r;", "  int t;", *("  " + line for line in check),
              "  initial begin", *("    " + line for line in run), "  end"]
    design += ["endinterface", "module top;", "  checks i();", "endmodule"] \
        if container == "interface" else ["endmodule"]
    return {name + ".sv": "\n".join(header + design) + "\n", name + ".expected": expected}


def files():
    out = {}
    for form, spec in FORMS.items():
        for prop in PROPERTIES:
            out |= test(form, spec, prop, "module", False)
        out |= test(form, spec, "delay", "module", True)
        for container in CONTAINERS[1:]:
            out |= test(form, spec, "next", container, False)
    for form, (spec, occurs, signal) in GLOBALS.items():
        for prop in PAST_GCLK:
            out |= test(form, spec, prop, "module", False, (occurs, signal))
        out |= test(form, spec, "rose_gclk", "interface", False, (occurs, signal))
    for prop in ("bool", "next", "past"):
        out |= test("global", GLOBALS["global"][0], prop, "module", False)
    out |= test("global", GLOBALS["global"][0], "delay", "interface", True)
    for form, spec in SAMPLED.items():
        for prop in ("bool", "delay", "next"):
            out |= test(form, spec, prop, "module", False)
        out |= test(form, spec, "delay", "interface", False)
        out |= test(form, spec, "delay", "module", True)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    written = files()
    stale = {p.name for p in OUT.glob(PREFIX + "*")} - written.keys()
    for name, text in written.items():
        path = OUT / name
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            stale.add(name)
            if not args.check:
                path.write_text(text, encoding="utf-8")
    if args.check:
        for name in sorted(stale):
            print("out of date; run tools/gen_sva_clock_matrix.py:", name, file=sys.stderr)
        return 1 if stale else 0
    for name in stale - written.keys():
        (OUT / name).unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
