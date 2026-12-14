#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of names through a handle in randomize() with
(1800-2023 18.7; docs/notes/randomize-handle-proposal.md; TEST_SUITE.md).

  tools/gen_randomize_receiver_matrix.py           # writes the files
  tools/gen_randomize_receiver_matrix.py --check   # exit 1 if a file differs

The approved rule is that a property through a handle that holds the
randomized object after pre_randomize is that property of the object.  A
property through any other handle is a value taken after pre_randomize
(18.5.11).  The first slice does not follow a rand handle to its object, so
a property of a rand handle's object is still the old value.  A null handle
takes the value branch, and the read through it is an evaluation error that
fails the call (18.5.12): kirimasim reports it as $error is, the call returns
0 and changes no variable, and the run goes on (RANDOMIZE_SPEC.md and
SCHEDULER_SPEC.md 16.2, approved 2026-12-15, #211, #212; version 1 expected
the run to end with exit code 2).  A rand handle read through the null handle
names no object, so it does not match the randomized one either.

The axes are the base handle (local, class property, this. property, alias,
changed by pre_randomize, another object, null) x the field (rand 2-state,
rand 4-state, non-rand, bit-select, rand handle then property) x the call
(a function outside the randomized class, a method of that class) x
rand_mode (0, 1) x constraint_mode (0, 1).  this. is not available to the
outside function, so that one base/call pair is not generated.

Every test constrains the selected field through the base handle to a value
different from its old value, then prints the call result, the selected
field of the randomized object, and mode_anchor.  mode_anchor is fixed by a
named constraint when constraint_mode is 1 and by an inline constraint when
it is 0; it makes the named-block mode visible without deciding the receiver
case.  A failed call leaves it at its old value, 0.  When another object's
value satisfies the handle constraint, an additional direct constraint keeps
the randomized object's selected field at its old value.  For the rand
handle's property, the leaf's own named constraint keeps x old instead,
because this slice reads x through h as a state value.  Thus no printed
value depends on an unconstrained draw.  The expected values below are a
table of the approved rule, never kirimasim outputs.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "randomize_receiver_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 2

BASES = ("local", "property", "this", "alias", "changed", "other", "null")
CALLS = ("function", "method")
RAND_MODES = (0, 1)
CONSTRAINT_MODES = (0, 1)

# name: (declarations, field after the base handle, old literal, fixed literal,
#        printed expression, old value, fixed value, is a random variable)
FIELDS = {
    "two_state": (["rand bit [3:0] two;"], "two", "4'd3", "4'd9", "o.two", 3, 9, True),
    "four_state": (["rand logic [3:0] four;"], "four", "4'd3", "4'd9", "o.four", 3, 9, True),
    "non_rand": (["logic [3:0] plain;"], "plain", "4'd3", "4'd9", "o.plain", 3, 9, False),
    "bit_select": (["rand logic [3:0] bits;"], "bits[1]", "1'b0", "1'b1", "o.bits[1]", 0, 1, True),
    "rand_handle": (["rand leaf h;"], "h.x", "4'd3", "4'd9", "o.h.x", 3, 9, True),
}

BASE_WORDS = {
    "local": "a local variable",
    "property": "a class property",
    "this": "a this. property",
    "alias": "an alias",
    "changed": "a handle changed by pre_randomize",
    "other": "a handle to another object",
    "null": "a null handle",
}
FIELD_WORDS = {
    "two_state": "a rand 2-state field",
    "four_state": "a rand 4-state field",
    "non_rand": "a non-rand field",
    "bit_select": "a bit-select of a rand field",
    "rand_handle": "a property of a rand handle's object",
}
CALL_WORDS = {
    "function": "a function outside the randomized class",
    "method": "a method of the randomized class",
}


def cases():
    for base, field, call, rand_mode, constraint_mode in itertools.product(
        BASES, FIELDS, CALLS, RAND_MODES, CONSTRAINT_MODES
    ):
        # In an inline with block this is the randomized object.  An outside
        # function has no such this, so this. is a method-only base handle.
        if base == "this" and call == "function":
            continue
        yield base, field, call, rand_mode, constraint_mode


def expected(field, base, rand_mode, constraint_mode):
    """The result, selected old/fixed value, and mode_anchor from the rule."""
    _, _, _, _, _, old, fixed, is_rand = FIELDS[field]
    if base == "null":
        # The evaluation error fails the call; nothing changes.
        return f"0 {old} 0\n"
    if not is_rand or field == "rand_handle":
        # A non-rand property is a field value.  The first slice also leaves
        # a property reached through a rand handle as a value of the state.
        ok, value = (1, old) if base == "other" else (0, old)
    elif rand_mode == 0:
        # The inactive random variable keeps its old value.  Through another
        # handle the comparison uses that object's satisfying old value.
        ok, value = (1, old) if base == "other" else (0, old)
    elif base == "other":
        # The handle constraint is true of the other object and does not fix
        # this object's field; the generated direct constraint keeps it old.
        ok, value = 1, old
    else:
        ok, value = 1, fixed
    anchor = constraint_mode if ok else 0
    return f"{ok} {value} {anchor}\n"


def receiver(base, call, field, rand_mode, constraint_mode):
    """Return the receiver expression, local declarations, and call arguments."""
    declarations = []
    arguments = []
    if call == "function":
        arguments.append("obj")
        if base == "local":
            declarations.append("    item receiver = obj;")
            expr = "receiver"
        elif base == "property":
            expr = "obj.peer"
        elif base == "alias":
            arguments.append("alias_handle")
            expr = "alias_handle"
        elif base == "changed":
            expr = "obj.moved"
        elif base == "other":
            arguments.append("other_handle")
            expr = "other_handle"
        else:  # null
            arguments.append("null_handle")
            expr = "null_handle"
        parameters = ["input item obj"] + [f"input item {name}" for name in arguments[1:]]
        signature = f"  function automatic bit outside({', '.join(parameters)});"
        actuals = ["o"] + ["other" if name == "other_handle" else name for name in arguments[1:]]
        call_line = f"    ok = outside({', '.join(actuals)});"
    else:
        if base == "local":
            declarations.append("    item receiver = this;")
            expr = "receiver"
        elif base == "property":
            expr = "peer"
        elif base == "this":
            expr = "this.peer"
        elif base == "alias":
            declarations.append("    item alias_handle = this;")
            expr = "alias_handle"
        elif base == "changed":
            expr = "this.moved"
        elif base == "other":
            expr = "other_handle"
        else:  # null
            declarations.append("    item null_handle = null;")
            expr = "null_handle"
        signature = "  function bit go(input item other_handle);" if base == "other" else "  function bit go();"
        call_line = "    ok = o.go(other);" if base == "other" else "    ok = o.go();"

    _, suffix, old_literal, fixed_literal, _, _, _, is_rand = FIELDS[field]
    constraints = [f"{expr}.{suffix} == {fixed_literal};"]
    if base == "other" and is_rand and field != "rand_handle" and rand_mode == 1:
        direct = f"obj.{suffix}" if call == "function" else f"this.{suffix}"
        constraints.append(f"{direct} == {old_literal};")
    if constraint_mode == 0:
        constraints.append("mode_anchor == 0;")
    return declarations, signature, " ".join(constraints), call_line


def source(field, base, call, rand_mode, constraint_mode):
    declarations = FIELDS[field][0]
    lines = ["class leaf;", "  rand bit [3:0] x;"]
    if field == "rand_handle":
        # The receiver rule does not follow h in this slice.  Fix x in its
        # own class so the printed old value cannot depend on the child draw.
        lines.append("  constraint keep_old { x == 4'd3; }")
    lines += ["endclass", "class item;"]
    lines += [f"  {declaration}" for declaration in declarations]
    lines += [
        "  rand bit mode_anchor;",
        "  item peer;",
        "  item moved;",
        "  constraint named { mode_anchor == 1; }",
    ]
    if field == "rand_handle":
        lines.append("  function new(); h = new; endfunction")
    if base == "changed":
        lines += ["  function void pre_randomize(); moved = this; endfunction"]

    locals_, signature, constraints, call_line = receiver(base, call, field, rand_mode, constraint_mode)
    if call == "function":
        lines += ["endclass", signature, *locals_, f"    return obj.randomize() with {{ {constraints} }};", "  endfunction"]
    else:
        lines += [signature, *locals_, f"    return randomize() with {{ {constraints} }};", "  endfunction", "endclass"]

    if field == "non_rand":
        mode_setting = f"    o.rand_mode({rand_mode});\n    o.mode_anchor.rand_mode(1);"
        old_setting = "    o.plain = 3;"
        other_setting = "    other.plain = 9;"
    elif field == "rand_handle":
        mode_setting = f"    o.h.x.rand_mode({rand_mode});"
        old_setting = "    o.h.x = 3;"
        other_setting = "    other.h.x = 9;"
    elif field == "bit_select":
        mode_setting = f"    o.bits.rand_mode({rand_mode});"
        old_setting = "    o.bits = 0;"
        other_setting = "    other.bits[1] = 1;"
    else:
        mode_setting = f"    o.{FIELDS[field][1]}.rand_mode({rand_mode});"
        old_setting = f"    o.{FIELDS[field][1]} = 3;"
        other_setting = f"    other.{FIELDS[field][1]} = 9;"

    lines += [
        "module top;",
        "  item o, other, alias_handle, null_handle;",
        "  initial begin",
        "    int ok;",
        "    o = new;",
        "    other = new;",
        old_setting,
        other_setting,
        "    o.peer = o;",
        "    o.moved = other;",
        "    alias_handle = o;",
        "    null_handle = null;",
        f"    o.constraint_mode({constraint_mode});",
        mode_setting,
        call_line,
        f'    $display("%0d %0d %0d", ok, {FIELDS[field][4]}, o.mode_anchor);',
        "  end",
        "endmodule",
    ]
    return lines


def header(name, field, base, call, rand_mode, constraint_mode, fails, null_error):
    description = (
        f"18.7: {FIELD_WORDS[field]} through {BASE_WORDS[base]} in {CALL_WORDS[call]}, "
        f"rand_mode={rand_mode}, constraint_mode={constraint_mode}"
    )
    lrm = "1800-2023 " + ("8.4 " if null_error else "")
    lrm += "18.4 18.4.1 18.5 18.5.11 18.5.12 18.6.2 18.6.3 18.7 18.8 18.9"
    lines = [
        "/*",
        f":name: {name}",
        f":description: {description}",
        ":tags: proc class random",
        ":type: simulation",
        f":lrm: {lrm}",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: no",
        ":nondeterministic: no",
        f":generator: gen_randomize_receiver_matrix.py@{VERSION}",
        ":top_module: top",
        f":expected_stdout: @{name}.expected",
    ]
    if null_error:
        lines.append(f":expected_stderr: @{name}.stderr")
    elif fails:
        lines.append(
            r":expected_stderr_regex: warning: randomize\(\) cannot meet the constraints .*\[kirima-randomize-failed\]"
        )
    lines += [
        "*/",
        "// Generated by tools/gen_randomize_receiver_matrix.py; change the generator, not this file.",
    ]
    return lines


def files():
    out = {}
    for base, field, call, rand_mode, constraint_mode in cases():
        name = f"{PREFIX}{base}_{field}_{call}_rand{rand_mode}_constraint{constraint_mode}"
        wanted = expected(field, base, rand_mode, constraint_mode)
        null_error = base == "null"
        fails = bool(wanted) and wanted[0] == "0"
        head = header(name, field, base, call, rand_mode, constraint_mode, fails, null_error)
        body = source(field, base, call, rand_mode, constraint_mode)
        out[f"{name}.sv"] = "\n".join(head + body) + "\n"
        out[f"{name}.expected"] = wanted
        if null_error:
            row = next(i for i, line in enumerate(body, 1) if "randomize() with" in line)
            message = "a constraint reads through a null class handle or an invalid index"
            out[f"{name}.stderr"] = f"{name}.sv:{len(head) + row}: error: {message} [$unit @ 0ns]\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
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
