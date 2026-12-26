#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of interface members read through virtual
interfaces under an implicit sensitivity (25.9; SCHEDULER_SPEC.md 6.3;
TEST_SUITE.md, "Mechanism matrix") in tests/suite/proc/.

  tools/gen_vif_sensitivity_matrix.py           # writes the files
  tools/gen_vif_sensitivity_matrix.py --check   # exit 1 if a file differs from what it would write

The rules (25.9, 9.2.2.2.1, 9.4.2.2; SCHEDULER_SPEC.md 6.3, amended
2026-12-15, #186):

- The components of a virtual interface cannot be in a sensitivity list.
  A read of an interface member through a virtual interface that would be
  part of the implicit sensitivity of always_comb or always_latch, in the
  block or in a function it calls, or of always @*, in its statement, is
  an error at the read; a read in a function names the procedure in a
  note.
- always @* does not look into the functions it calls, so a read there
  is no error, and @* waits only on the function's arguments.
- An explicit event control is a procedural statement and may wait on
  such a member in any procedure; always_ff with an explicit clock may
  read it; an implicit sensitivity may read the handle itself, and a
  member of an interface instance named directly.
- A handle reached through a class object adds nothing to an implicit
  sensitivity (9.2.2.2.1), and reading a member through it is no error:
  always_comb runs once at time 0 and not again when the member
  changes.
- A function of the interface that the block calls through a handle reads
  the members of its own instance by their names, so the block is
  sensitive to them, and to the handle (9.2.2.2.1).

The axes of the errors: the procedure (always_comb, always_latch,
always @*), how the handle is named (a variable, an element of an array
of handles, a handle to a modport), and where the read is (in the block,
in a function the block calls). One design holds the legal neighbours,
another the read through a class object, and two more the functions called
through a handle: the procedure x the handle x the function (one that
reads the member, one that calls that one), called by the block or by a
function of the module that the block calls. After each change of a member
or of the handles they print what the blocks hold, which is the member of
the instance that the handle holds. How often a block runs is not shown:
a change in another instance may wake it.
The expected outputs follow from the rules above, without reading
kirimasim's code.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
PREFIX = "vif_sensitivity_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

PROCEDURES = [("comb", "always_comb", "always_comb {body}"),
              ("latch", "always_latch", "always_latch if (gate) {body}"),
              ("star", "always @*", "always @* {body}")]
# (key, the declaration of the handle, the expression of the read).
HANDLES = [("variable", "virtual bus_if selected = bus;", "selected.payload"),
           ("element", "virtual bus_if handles[2] = '{bus, bus};", "handles[1].payload"),
           ("modport", "virtual bus_if.reader selected = bus;", "selected.payload")]
PLACES = ["block", "function"]

# What always_comb reads of a member through a handle:
# (key, the expression after the name of the handle).
MEMBERS = [("part", "payload[3:0]"), ("array", "row[1]"), ("array_part", "row[1][2:0]"),
           ("structure", "s.n"), ("structure_part", "s.n[3:0]"), ("structure_array", "s.a[1]"),
           ("structure_array_at", "s.a[at]"), ("structure_array_part", "s.a[1][2:0]"),
           ("array_structure", "t[1].n"), ("array_structure_array", "t[1].a[1]"),
           ("packed_member", "p.hi"), ("net", "w"), ("modport", None)]
WIDE_INTERFACE = ["typedef struct { int n; logic [3:0] a[2]; } row_t;",
                  "typedef struct packed { logic [3:0] hi, lo; } pair_t;",
                  "interface bus_if;", "  int payload;", "  logic [7:0] row[2];", "  row_t s, t[2];",
                  "  pair_t p;", "  wire [7:0] w;", "  modport reader(input s);", "endinterface"]

INTERFACE = ["interface bus_if;", "  int payload;", "  bit flag;",
             "  modport reader(input payload, input flag);", "endinterface"]


def header(name, description, lines_after, simulation=False):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc",
            ":type: " + ("simulation" if simulation else "elaboration"),
            ":lrm: 1800-2023 25.9 9.2.2.2.1 9.4.2.2", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_vif_sensitivity_matrix.py@{VERSION}"] + lines_after


def error_test(procedure, handle, place):
    pkey, what, form = procedure
    hkey, declaration, read = handle
    name = f"{PREFIX}{pkey}_{hkey}_{place}"
    body = ["module top;", "  bus_if bus();", f"  {declaration}", "  bit gate = 1;",
            "  int observed;"]
    if place == "function":
        argument = "virtual bus_if.reader" if hkey == "modport" else "virtual bus_if"
        body += [f"  function automatic int get({argument} v);", "    return v.payload;"]
        at = len(body)
        body.append("  endfunction")
        column = len("    return ") + 1
        call = "get(handles[1])" if hkey == "element" else "get(selected)"
        statement = form.format(body=f"observed = {call};")
        body.append(f"  {statement}")
        note = len(body)
    else:
        statement = form.format(body=f"observed = {read};")
        body.append(f"  {statement}")
        at = len(body)
        column = 2 + statement.index(read) + 1
        note = None
    body += ["  initial begin", "    #1 bus.payload = 47;", '    #1 $display("observed=%0d", observed);',
             "  end", "endmodule"]
    message = (f"a read through a virtual interface cannot be part of the implicit sensitivity "
               f"of {what} (IEEE 1800-2023 25.9)")
    # The lines before the module: the header, its four lines after the
    # fields, and the interface.
    head_len = len(header(name, "", ["", "", "", ""])) + len(INTERFACE)
    lines_after = [f":should_fail_because: the implicit sensitivity of {what} would hold a "
                   "member read through a virtual interface",
                   f":expected_error: {head_len + at}:{column}: error: {message}", "*/",
                   "// Generated by tools/gen_vif_sensitivity_matrix.py; change the generator, "
                   "not this file."]
    where = "in a function it calls" if place == "function" else "in the block"
    description = (f"illegal: {what} reads a member through a virtual interface "
                   f"({hkey}) {where}")
    lines = header(name, description, lines_after) + INTERFACE + body
    del note
    return name, lines


def member_test(key, member):
    name = f"{PREFIX}member_{key}"
    kind = "virtual bus_if" if member else "virtual bus_if.reader"
    read = f"selected.{member or 's.a[1]'}"
    statement = f"  always_comb observed = {read};"
    message = ("a read through a virtual interface cannot be part of the implicit sensitivity "
               "of always_comb (IEEE 1800-2023 25.9)")
    body = ["module top;", "  bus_if bus();", f"  {kind} selected = bus;", "  bit at = 1;",
            "  int observed;", statement, "endmodule"]
    line = len(header(name, "", [""] * 4)) + len(WIDE_INTERFACE) + body.index(statement) + 1
    lines = header(name, f"illegal: always_comb reads {read} through a virtual interface", [
        ":should_fail_because: the implicit sensitivity of always_comb would hold a member read "
        "through a virtual interface",
        f":expected_error: {line}:{statement.index(read) + 1}: error: {message}", "*/",
        "// Generated by tools/gen_vif_sensitivity_matrix.py; change the generator, "
        "not this file."])
    return name, lines + WIDE_INTERFACE + body


def legal_test():
    name = f"{PREFIX}legal"
    lines = header(name, "the legal neighbours of a read through a virtual interface: explicit "
                   "event controls, always_ff, a function called by always @*, the handle "
                   "itself and an instance named directly", [
                       ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                       "// Generated by tools/gen_vif_sensitivity_matrix.py; change the "
                       "generator, not this file.", "`timescale 1ns/1ns"], simulation=True)
    lines += INTERFACE + [
        "module top;", "  bus_if bus();", "  virtual bus_if selected = bus;",
        "  virtual bus_if.reader reader = bus;", "  bit clk;",
        "  int ff_seen, event_seen, star_seen, direct_seen, waits;", "  bit is_null;",
        "  function automatic int get(virtual bus_if v);", "    return v.payload;",
        "  endfunction",
        "  always_ff @(posedge clk) ff_seen <= selected.payload;",
        "  always @(selected.payload) event_seen = selected.payload;",
        "  always @* star_seen = get(selected);",
        "  always_comb direct_seen = bus.payload;",
        "  always_comb is_null = selected == null;",
        "  task automatic count_flags(virtual bus_if.reader r);",
        "    repeat (2) begin", "      @(posedge r.flag);", "      waits++;", "    end",
        "  endtask",
        "  initial count_flags(reader);",
        "  initial begin",
        "    #1 bus.payload = 47;",
        "    #1 clk = 1;",
        "    #1 bus.flag = 1;",
        "    #1 bus.flag = 0;",
        "    #1 bus.flag = 1;",
        "    #1 bus.payload = 9;",
        '    #1 $display("ff=%0d event=%0d star=%0d direct=%0d null=%0d waits=%0d", ff_seen, '
        "event_seen, star_seen, direct_seen, is_null, waits);",
        "  end", "endmodule"]
    return name, lines, ["ff=47 event=9 star=0 direct=9 null=0 waits=2"]


def class_test():
    name = f"{PREFIX}class"
    lines = header(name, "a member read through a virtual interface held by a class object adds "
                   "nothing to the implicit sensitivity of always_comb and is no error", [
                       ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                       "// Generated by tools/gen_vif_sensitivity_matrix.py; change the "
                       "generator, not this file.", "`timescale 1ns/1ns"], simulation=True)
    lines += INTERFACE + [
        "class holder;", "  virtual bus_if v;", "  function new(virtual bus_if b);", "    v = b;",
        "  endfunction", "endclass", "module top;", "  bus_if bus();", "  holder h = new(bus);",
        "  int seen;", "  always_comb seen = h.v.payload;", "  initial begin",
        '    #1 $display("before=%0d", seen);', "    bus.payload = 47;",
        '    #1 $display("after=%0d", seen);', "  end", "endmodule"]
    return name, lines, ["before=0", "after=0"]


def calls_test(relay):
    name = PREFIX + ("relay" if relay else "calls")
    lines = header(name, "always_comb and always_latch follow the members that a function of the "
                   "interface reads when " + ("a function that they call calls" if relay else
                                              "they call") +
                   " it through a virtual interface", [
                       ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                       "// Generated by tools/gen_vif_sensitivity_matrix.py; change the "
                       "generator, not this file.", "`timescale 1ns/1ns"], simulation=True)
    handles = ["selected", "handles[1]", "reader"]
    reads = [(procedure, f"{handle}.{function}()") for procedure, _, _ in PROCEDURES[:2]
             for handle in handles for function in ("get", "pass")]
    lines += [
        "interface bus_if;", "  int payload;", "  function automatic int get();",
        "    return payload;", "  endfunction", "  function automatic int pass();",
        "    return get();", "  endfunction", "  modport reader(import get, import pass);",
        "endinterface", "module top;", "  bus_if first(), second();",
        "  virtual bus_if selected = first;", "  virtual bus_if handles[2] = '{second, first};",
        "  virtual bus_if.reader reader = first;", "  bit gate = 1;",
        f"  int seen[{len(reads)}];"]
    if relay:
        lines += [f"  function int relay{i}(); return {call}; endfunction"
                  for i, (_, call) in enumerate(reads)]
        reads = [(procedure, f"relay{i}()") for i, (procedure, _) in enumerate(reads)]
    for i, (procedure, call) in enumerate(reads):
        condition = "if (gate) " if procedure == "latch" else ""
        lines.append(f"  always_{procedure} {condition}seen[{i}] = {call};")
    lines.append("  initial begin")
    stdout = []
    members, held = {"first": 0, "second": 0}, "first"
    for target, value in (("first", 5), ("second", 6), ("first", 7), (None, "second"),
                          ("second", 8), ("first", 9), (None, "first")):
        if target is None:
            held = value
            lines.append(f"    #1 selected = {held}; handles[1] = {held}; reader = {held};")
        else:
            members[target] = value
            lines.append(f"    #1 {target}.payload = {value};")
        lines.append('    #1 foreach (seen[i]) $write("%0d ", seen[i]);')
        lines.append("    $display;")
        stdout.append(f"{members[held]} " * len(reads))
    return name, lines + ["  end", "endmodule"], stdout


def files():
    out = {}
    for procedure in PROCEDURES:
        for handle in HANDLES:
            for place in PLACES:
                if procedure[0] == "star" and place == "function":
                    continue
                name, lines = error_test(procedure, handle, place)
                out[f"{name}.sv"] = "\n".join(lines) + "\n"
    for key, member in MEMBERS:
        name, lines = member_test(key, member)
        out[f"{name}.sv"] = "\n".join(lines) + "\n"
    for name, lines, stdout in (legal_test(), class_test(), calls_test(False),
                                calls_test(True)):
        out[f"{name}.sv"] = "\n".join(lines) + "\n"
        out[f"{name}.expected"] = "\n".join(stdout) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    out = files()
    for name, text in out.items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_vif_sensitivity_matrix: {name} is out of date; run "
                      "tools/gen_vif_sensitivity_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    if args.check:
        for path in sorted(OUT.glob(f"{PREFIX}*")):
            if path.name not in out:
                print(f"gen_vif_sensitivity_matrix: {path.name} is not generated; remove it",
                      file=sys.stderr)
                bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
