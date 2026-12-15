#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate timing check conditions that combine signals (31.7, #200).

31.7 lets an event of a timing check be conditioned with &&& by one
conditioning signal. When a check needs more than one, the logic that
combines them is put in a separate signal outside the specify block, and
that signal conditions the event. slang accepted a condition that combines
two signals in place. The slang fork patch "Reject timing check conditions
that combine several signals" reports a condition that refers to more than
one net or variable; constants and bits of one vector are not more signals.

Axes of the illegal cases: the event that carries the condition (the
reference event or the data event of a check with two events, the event of
a check with one) x how the two signals meet (&&, & with ~, an === with a
scalar constant, ?:) x the spelling of the signals (two scalar ports, bits
of two vector ports, a port and a net of the module). The container of the
specify block (a cell instantiated once, a cell instantiated in a generate
loop, a cell instantiated with two parameter values, the top module itself)
turns with the cells, and so does the timing check. Legal neighbours,
accepted with and without the patch: conditions on one signal in each form
that 31.7 lists, a vector whose least significant bit is used, and the
combined signal outside the specify block that the clause asks for.
Conditions on both events of one check, each on one signal, are not
generated: whether 31.7 counts those as two conditioning signals is not
confirmed.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "syntax"
VERSION = 1
PREFIX = "timing_condition_signals"
GENERATOR = f"gen_{PREFIX}_matrix.py"
MESSAGE = ("timing check condition must depend on a single conditioning signal, but refers "
           "to both '{}' and '{}'")
# Checks with two events: the call with R for the reference event and D for
# the data event.
TWO = ("$setup(D, R, 3);", "$hold(R, D, 1);", "$setuphold(R, D, 1, 1);",
       "$recovery(R, D, 2);", "$removal(R, D, 2);", "$recrem(R, D, 1, 1);", "$skew(R, D, 2);",
       "$timeskew(R, D, 2);", "$fullskew(R, D, 2, 2);", "$nochange(R, D, 0, 0);")
ONE = ("$period(R, 10);", "$width(R, 5);")
PLACES = {"reference": "the reference event of a check with two events",
          "data": "the data event of a check with two events",
          "single": "the event of a check with one event"}
FORMS = {"and": ("&&", "{} && {}"), "bitwise": ("& with ~", "{} & ~{}"),
         "compare": ("=== with a scalar constant", "({} | {}) === 1'b1"),
         "conditional": ("?:", "({} ? {} : 1'b0)")}
# spelling: description, the two signals, and their names in the message.
SPELLINGS = {"ports": ("two scalar ports", ("en1", "en2"), ("en1", "en2")),
             "selects": ("bits of two vector ports", ("v1[0]", "v2[1]"), ("v1", "v2")),
             "local": ("a port and a net of the module", ("en1", "loc"), ("en1", "loc"))}
CONTAINERS = {"cell": "a cell instantiated once",
              "generate": "a cell instantiated in a generate loop",
              "param": "a cell instantiated with two parameter values",
              "top": "the top module itself"}
# Conditions on one signal: description and the condition.
SINGLE = (("a scalar port", "en1"), ("~ of a scalar port", "~en1"),
          ("a scalar port === 1'b1", "en1 === 1'b1"), ("a scalar port != 0", "en1 != 0"),
          ("a vector port, whose least significant bit is used", "v1"),
          ("the combined signal outside the specify block", "both"))


def call(place, index, condition):
    """The timing check with the condition on the event of the place."""
    reference, data = "posedge clk", "d"
    if place == "data":
        data += f" &&& {condition}"
    else:
        reference += f" &&& {condition}"
    check = ONE[index % len(ONE)] if place == "single" else TWO[index % len(TWO)]
    return check.replace("R", reference).replace("D", data)


def design(container, check):
    declarations = ["  wire loc, both;", "  assign loc = d;", "  assign both = en1 & en2;",
                    "  specify", f"    {check}", "  endspecify"]
    values = ["  logic clk = 0, d = 0, en1 = 1, en2 = 1;", "  logic [1:0] v1 = 1, v2 = 2;"]
    if container == "top":
        return ["`timescale 1ns/1ns", "module top;"] + values + declarations + ["endmodule"]
    cell = (["`timescale 1ns/1ns",
             "module tcell #(parameter int P = 0) (input wire clk, d, en1, en2,",
             "                                     input wire [1:0] v1, v2);"]
            + declarations + ["endmodule"])
    connections = "(clk, d, en1, en2, v1, v2)"
    instances = {
        "cell": [f"  tcell u{connections};"],
        "generate": ["  for (genvar g = 0; g < 2; g++) begin : gb", f"    tcell u{connections};",
                     "  end"],
        "param": [f"  tcell #(.P(1)) u1{connections};", f"  tcell #(.P(2)) u2{connections};"],
    }[container]
    return cell + ["module top;"] + values + instances + ["endmodule"]


def header(name, description, extra):
    return ["/*", f":name: {name}", f":description: {description} (#200)",
            ":tags: specify timing", ":type: elaboration", ":lrm: 1800-2023 31.7",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            ":issue: 200", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"] + extra + [
            "*/", f"// Generated by tools/{GENERATOR}; edit the generator."]


def illegal(place, form, spelling, container, index):
    description, (first, second), (one, two) = SPELLINGS[spelling]
    condition = FORMS[form][1].format(first, second)
    check = call(place, index, condition)
    name = f"{PREFIX}_{place}_{form}_{spelling}"
    text = (f"A condition that combines {description} with {FORMS[form][0]} on "
            f"{PLACES[place]}, {check.split('(')[0]}, in {CONTAINERS[container]}")
    lines = header(name, text, [":should_fail_because: x", ":expected_error: x"])
    lines += design(container, check)
    number = next(i for i, line in enumerate(lines, 1) if line.strip() == check)
    line = lines[number - 1]
    column = line.index(second, line.index("&&&")) + 1
    reason = ("the condition depends on two conditioning signals, which 31.7 requires to be "
              "combined in a separate signal outside the specify block")
    extra = [f":should_fail_because: {reason}",
             f":expected_error: {number}:{column}: error: {MESSAGE.format(one, two)}"]
    lines = header(name, text, extra) + design(container, check)
    return {name + ".sv": "\n".join(lines) + "\n"}


def legal(place, container, index):
    description, condition = SINGLE[index % len(SINGLE)]
    check = call(place, index, condition)
    name = f"{PREFIX}_legal_{place}_{container}"
    text = (f"A condition on {description} on {PLACES[place]}, {check.split('(')[0]}, in "
            f"{CONTAINERS[container]}")
    lines = header(name, text, []) + design(container, check)
    return {name + ".sv": "\n".join(lines) + "\n"}


def files():
    out = {}
    containers = tuple(CONTAINERS)
    index = 0
    for place in PLACES:
        for f, form in enumerate(FORMS):
            for s, spelling in enumerate(SPELLINGS):
                container = containers[(f + s) % len(containers)]
                out.update(illegal(place, form, spelling, container, index))
                index += 1
    index = 0
    for place in PLACES:
        for container in containers:
            out.update(legal(place, container, index))
            index += 1
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/{GENERATOR}", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
