#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The place that a diagnostic of kirimasim names when the construct comes
from a macro (IEEE 1800-2023 22.5.1; CLI.md 4; TEST_SUITE.md).

  tools/gen_diagnostic_macro_place_matrix.py           # writes the files
  tools/gen_diagnostic_macro_place_matrix.py --check   # exit 1 if a file differs

The rule: a message with a source position has the form of slang's
diagnostics (CLI.md 4), and names the place slang names for its own: out
of every macro expansion, the invocation in the file for text of a macro
body, and the place where an argument's text is written for text of an
argument. The same holds for every kind of diagnostic of kirimasim's
front: an error of the input, an unsupported construct, an error of the
query checks and a warning; slang's own error is the control.

The matrix: the diagnostic (an error of the input: `$timeformat` with a
unit out of range; an unsupported construct: `$save`, which P11 keeps
out; an error of the query checks: `$bits` of a call returning a string;
a warning: a bin value the coverpoint type does not hold; slang's error:
a seed that is not a variable) x the placement (written directly, a
macro body, a macro argument, a macro body that invokes another macro, an
argument passed through two macros, an argument on the line after the
invocation, an argument given inside another macro's body) x the
container (a module, an interface, a package function or a package's
covergroup, a class method or an embedded covergroup). The expected
place is computed below from the rule; no other simulator's output is
used. Errors are elaboration tests with :expected_error:; the warning is
a simulation test whose standard error is compared. The suite skips a
test whose error is an unsupported construct (TEST_SUITE.md), so those
designs go to tests/cli/diagnostic_macro_place/ instead, with the line
expected on standard error; tests/cli/run_diagnostic_macro_place_tests.py
compares it and the place of `first_error` in the result file (CLI.md
2.8).
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "syntax"
CLI_OUT = ROOT / "tests" / "cli" / "diagnostic_macro_place"
PREFIX = "diagnostic_macro_place_"
# The version of the rules below (TEST_SUITE.md, :generator:).
VERSION = 1
# kind: (the construct, the text where the diagnostic points, the message,
# whether it is a statement (else a declaration), clause)
KINDS = {
    "error": ('$timeformat(5, 0, "", 0);', "$timeformat",
              "error: $timeformat unit must be between -15 and 2", True, "20.4.2"),
    "unsupported": ('$save("x");', "$save",
                    "error: unsupported: system task $save (not implemented yet)", True, "D.4"),
    "query": ('$display("%0d", $bits(f()));', "$bits",
              "error: $bits cannot use a function call with a dynamically sized return type "
              "(IEEE 1800-2023 20.6.2)", True, "20.6.2"),
    "warning": ("covergroup cg; coverpoint v { bins b = {300}; } endgroup", "300",
                "warning: a coverage bin value that the coverpoint type does not hold takes no "
                "part (19.5.7)", False, "19.5.7"),
    "slang": ("x = $random(5);", "5)", "error: expression is not assignable", True, "20.14.1"),
}
PLACEMENTS = ("direct", "body", "argument", "nested_body", "nested_argument", "next_line",
              "argument_in_body")
CONTAINERS = ("module", "interface", "package", "class")
# Declarations every container has: what the constructs use.
DECLS = ["logic [7:0] v;", "int x;",
         'function automatic string f(); return "ab"; endfunction']
DEFINES = ["`define BODY_S {s}", "`define ARG(s) s", "`define OUTER `BODY_S",
           "`define PASS(s) `ARG(s)", "`define WRAP `ARG({s})"]


def placed(placement, construct):
    """The lines that put the construct in the code, and the text in them
    whose start the diagnostic names: the construct's own text, or the
    grave accent of the invocation in the file."""
    if placement == "direct":
        return [construct], None
    if placement == "body":
        return ["`BODY_S"], "`BODY_S"
    if placement == "argument":
        return [f"`ARG({construct})"], None
    if placement == "nested_body":
        return ["`OUTER"], "`OUTER"
    if placement == "nested_argument":
        return [f"`PASS({construct})"], None
    if placement == "next_line":
        return ["`ARG(", f"  {construct})"], None
    return ["`WRAP"], "`WRAP"


def container_lines(container, statement, items, inner):
    """The design: the code lines (inner) go in a procedure or, for a
    declaration, among the items."""
    pad = "    " if container in ("module", "interface") else "      "
    body = [pad + line for line in inner]
    if container == "module":
        head = ["module top;"] + ["  " + d for d in items]
        proc = ["  initial begin"] + body + ["  end"] if statement else \
            ["  " + line for line in inner]
        return head + proc + ["endmodule"]
    if container == "interface":
        head = ["interface I;"] + ["  " + d for d in items]
        proc = ["  initial begin"] + body + ["  end"] if statement else \
            ["  " + line for line in inner]
        return head + proc + ["endinterface", "module top;", "  I i();", "endmodule"]
    if container == "package":
        head = ["package pk;"] + ["  " + d for d in items]
        proc = ["  function automatic void run();"] + body + ["  endfunction"] if statement \
            else ["  " + line for line in inner] + ["  function automatic void run();",
                                                    "    cg c = new;", "  endfunction"]
        return head + proc + ["endpackage", "module top;", "  initial pk::run();", "endmodule"]
    head = ["package pk;", "  class C;"] + ["    " + d for d in items]
    if statement:
        proc = ["    function void run();"] + body + ["    endfunction"]
    else:
        proc = ["    " + line for line in inner] + ["    function new();", "      cg = new;",
                                                    "    endfunction",
                                                    "    function void run();",
                                                    "    endfunction"]
    return head + proc + ["  endclass", "endpackage", "module top;", "  pk::C c = new;",
                          "  initial c.run();", "endmodule"]


def design(name, kind, placement, container):
    construct, anchor, message, statement, clause = KINDS[kind]
    inner, invocation = placed(placement, construct)
    lines = container_lines(container, statement, DECLS, inner)
    defines = [d.format(s=construct) for d in DEFINES]
    head = ["/*", f":name: {name}",
            ":description: A diagnostic of a construct that comes from a macro names the place "
            "slang names for its own: the invocation for a macro body, the written text for an "
            "argument.",
            ":tags: syntax preprocessor diagnostic", f":lrm: 1800-2023 22.5.1 {clause}",
            ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
            f":generator: gen_diagnostic_macro_place_matrix.py@{VERSION}", ":top_module: top"]
    tail = ["*/", "// Generated by tools/gen_diagnostic_macro_place_matrix.py; change the "
            "generator, not this file."] + defines + lines
    # The header has a fixed number of lines once its items are known, so
    # place the code first and number it after.
    if kind == "unsupported":
        head += [":type: elaboration", f":expected_stderr: @{name}.stderr"]
    elif statement:
        head += [":type: elaboration", f":should_fail_because: {message.split(': ', 1)[1]}",
                 ":expected_error: {place}: " + message]
    else:
        head += [":type: simulation", f":expected_stdout: @{name}.expected",
                 f":expected_stderr: @{name}.stderr"]
    text_lines = head + tail
    # The line that holds the diagnostic's place, and its column.
    target = invocation if invocation else anchor
    first = len(head) + 2 + len(defines)
    for i in range(first, len(text_lines)):
        line = text_lines[i]
        start = line.find(target)
        if start >= 0 and (invocation or placement != "next_line" or "`ARG(" not in line):
            place = f"{i + 1}:{start + 1}"
            break
    else:
        raise SystemExit(f"{name}: no place for {target!r}")
    out = {}
    text = "\n".join(text_lines).replace("{place}", place) + "\n"
    where = CLI_OUT if kind == "unsupported" else OUT
    out[where / f"{name}.sv"] = text
    if kind == "unsupported":
        out[where / f"{name}.stderr"] = f"{name}.sv:{place}: {message}\n"
    elif not statement:
        out[where / f"{name}.expected"] = ""
        out[where / f"{name}.stderr"] = f"{name}.sv:{place}: {message}\n"
    return out


def files():
    out = {}
    for kind in KINDS:
        for placement in PLACEMENTS:
            for container in CONTAINERS:
                name = f"{PREFIX}{kind}_{placement}_{container}"
                out.update(design(name, kind, placement, container))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    if not args.check:
        CLI_OUT.mkdir(parents=True, exist_ok=True)
    present = {p for d in (OUT, CLI_OUT) if d.exists() for p in d.glob(PREFIX + "*")}
    stale = []
    for path, text in wanted.items():
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for path in sorted(present - set(wanted)):
        stale.append(path)
        if not args.check:
            path.unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    designs = sum(1 for path in wanted if path.suffix == ".sv")
    print(f"diagnostic macro place matrix: {designs} designs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
