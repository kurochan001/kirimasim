#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate cycles among named sequences through actual arguments (16.8, #195).

16.8 makes a cyclic dependency among named sequences an error. The
dependencies are the edges of a graph over the named sequences: one goes
from a sequence to each sequence that its declaration instantiates, and
from a sequence to each sequence instantiated within an actual argument of
one of its instances. slang followed declarations only, so an instance
s7(s9(b), a) where s9 itself instantiates s7 was accepted. The slang fork
patch "Follow actual arguments in the cycle rule for named sequences"
follows both. An instance of s7 with another instance of s7 in an actual
argument makes an edge from s7 to itself, which the rule counts as a cycle
too.

Axes of the illegal cases: the place that closes the cycle (the declaration
of the sequence in the actual instantiates s7; a chain of two declarations
does; the actual is an instance of s7 itself) x the spelling (actuals by
position, actuals by name, sequences of a package named with q::) x the
container of the outer instance (an assertion of a module, a property
declaration, a sequence declaration, cover sequence, an assertion of an
interface). How the actual holds the instance (alone, under ##1, with
.triggered, or inside the actual of another sequence) turns with the cells.
Legal neighbours, accepted with and without the patch: an actual that
instantiates a sequence that does not reach s7, s9 beside rather than inside
an actual of s7, s7 inside an actual of another sequence, and a property
instance in an actual of the same property (16.8 covers named sequences
only).
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
VERSION = 1
PREFIX = "sequence_cycle_actual"
GENERATOR = f"gen_{PREFIX}_matrix.py"
DECLS = ["sequence s7(x, y); y ##1 x; endsequence",
         "sequence s9(u); s7(u, u); endsequence",
         "sequence s10(u); s11(u); endsequence",
         "sequence s11(u); s7(u, u); endsequence",
         "sequence leaf(u); u ##1 u; endsequence",
         "property pp(x); x; endproperty"]
# place: description, the instance in the actual, and the declaration whose
# s7(u, u) closes the cycle (None: the instance in the actual itself).
PLACES = {
    "decl": ("the declaration of the sequence in the actual instantiates s7", "s9(b)", "s9"),
    "chain": ("a chain of two declarations from the sequence in the actual instantiates s7",
              "s10(b)", "s11"),
    "self": ("the actual is an instance of s7 itself", "s7(b, a)", None),
}
FORMS = {
    "bare": ("alone", "{}"),
    "delay": ("under ##1", "{} ##1 c"),
    "triggered": ("with .triggered", "{}.triggered"),
    "nested": ("inside the actual of another sequence", "leaf({})"),
}
SPELLINGS = {"positional": "actuals by position", "named": "actuals by name",
             "package": "sequences of a package"}
CONTAINERS = {
    "assert": "an assertion of a module",
    "property": "a property declaration",
    "sequence": "a sequence declaration",
    "cover": "cover sequence",
    "interface": "an assertion of an interface",
}


def qualify(text, spelling):
    if spelling != "package":
        return text
    for name in ("s7(", "s9(", "s10(", "leaf(", "pp("):
        text = text.replace(name, "q::" + name)
    return text


def outer(actual, spelling):
    """The instance of s7 whose first actual is the given text."""
    if spelling == "named":
        return f"s7(.x({actual}), .y(a))"
    return qualify(f"s7({actual}, a)", spelling)


def design(container, spelling, instance):
    """A design whose container holds the instance."""
    decls = [] if spelling == "package" else DECLS
    package = (["package q;"] + ["  " + d for d in DECLS] + ["endpackage"]
               if spelling == "package" else [])
    if container == "interface":
        return (package + ["interface unit(input logic clk);", "  logic a = 1, b = 1, c = 1;"]
                + ["  " + d for d in decls]
                + [f"  assert property (@(posedge clk) {instance});", "endinterface",
                   "module top;", "  logic clk = 0;", "  unit u(clk);", "endmodule"])
    body = {
        "assert": [f"assert property (@(posedge clk) {instance});"],
        "property": [f"property p; @(posedge clk) {instance}; endproperty",
                     "assert property (p);"],
        "sequence": [f"sequence t; @(posedge clk) {instance}; endsequence",
                     "assert property (t);"],
        "cover": [f"cover sequence (@(posedge clk) {instance});"],
    }[container]
    return (package + ["module top;", "  logic clk = 0, a = 1, b = 1, c = 1;"]
            + ["  " + d for d in decls + body] + ["endmodule"])


def header(name, description, extra):
    return ["/*", f":name: {name}", f":description: {description} (#195)",
            ":tags: assertion sequence", ":type: elaboration", ":lrm: 1800-2023 16.8",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            ":issue: 195", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"] + extra + [
            "*/", f"// Generated by tools/{GENERATOR}; edit the generator."]


def illegal(place, spelling, container, form):
    description, inner, closer = PLACES[place]
    instance = outer(FORMS[form][1].format(inner), spelling)
    name = f"{PREFIX}_{place}_{spelling}_{container}"
    text = (f"An instance of s7 whose actual holds an instance {FORMS[form][0]}, where "
            f"{description}, with {SPELLINGS[spelling]}, in {CONTAINERS[container]}")
    lines = header(name, text, [":should_fail_because: x", ":expected_error: x"])
    lines += design(container, spelling, instance)
    if closer is None:
        number = next(i for i, line in enumerate(lines, 1)
                      if instance in line and not line.startswith(":"))
        line = lines[number - 1]
        column = line.index(qualify(inner, spelling), line.index(instance) + 1) + 1
    else:
        number = next(i for i, line in enumerate(lines, 1)
                      if line.strip().startswith(f"sequence {closer}(u);"))
        column = lines[number - 1].index("s7(u, u)") + 1
    reason = ("s7 depends on the sequence in its actual (16.8), and that sequence depends on s7,"
              " so the named sequences depend on each other in a cycle")
    if closer is None:
        reason = ("an instance of s7 holds an instance of s7 in an actual, an edge from s7 to"
                  " itself, which is a cycle of the graph of 16.8")
    extra = [f":should_fail_because: {reason}",
             f":expected_error: {number}:{column}: error: sequence 's7' is recursive"]
    lines = header(name, text, extra) + design(container, spelling, instance)
    return {name + ".sv": "\n".join(lines) + "\n"}


LEGAL = {
    "leaf": ("an instance of s7 whose actual instantiates a sequence that does not reach s7",
             "s7(leaf(b), a)"),
    "beside": ("s9 concatenated after an instance of s7 instead of inside its actual",
               "s7(b, a) ##1 s9(b)"),
    "outer_other": ("an instance of s7 inside the actual of another sequence", "leaf(s7(b, a))"),
}


def legal_files():
    out = {}
    for f, form in enumerate(LEGAL):
        for c, container in enumerate(CONTAINERS):
            spelling = tuple(SPELLINGS)[(f + c) % len(SPELLINGS)]
            description, instance = LEGAL[form]
            if spelling == "named" and form != "beside":
                instance = instance.replace("s7(b, a)", "s7(.x(b), .y(a))")
                instance = instance.replace("s7(leaf(b), a)", "s7(.x(leaf(b)), .y(a))")
            instance = qualify(instance, spelling)
            name = f"{PREFIX}_legal_{form}_{container}"
            text = f"{description[0].upper()}{description[1:]}, with {SPELLINGS[spelling]}, in "
            text += CONTAINERS[container]
            lines = header(name, text, []) + design(container, spelling, instance)
            out[name + ".sv"] = "\n".join(lines) + "\n"
    for container in ("assert", "interface"):
        name = f"{PREFIX}_legal_property_{container}"
        text = ("A property instance in an actual of the same property, which 16.8 does not "
                f"cover, in {CONTAINERS[container]}")
        lines = header(name, text, []) + design(container, "positional", "pp(pp(b))")
        out[name + ".sv"] = "\n".join(lines) + "\n"
    return out


def files():
    out = {}
    forms = tuple(FORMS)
    for p, place in enumerate(PLACES):
        for s, spelling in enumerate(SPELLINGS):
            for c, container in enumerate(CONTAINERS):
                out.update(illegal(place, spelling, container, forms[(s + c) % len(forms)]))
    out.update(legal_files())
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
