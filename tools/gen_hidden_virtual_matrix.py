#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of class members that have the name of a virtual
method of a class above them (8.14, 8.20, 8.21, 8.26; TEST_SUITE.md,
"Mechanism matrix"), in tests/suite/proc/.

  tools/gen_hidden_virtual_matrix.py           # writes the files
  tools/gen_hidden_virtual_matrix.py --check   # exit 1 if a file differs

A member that is no method hides the name in its class and the classes below
it (8.14) and overrides nothing, so a call through a handle of a class above
runs the method that the object had before. A method further down overrides the
hidden one again, as a virtual method overrides the methods of all its base
classes (8.20).

One file for each kind of member and of method. The axes in it:
- the class of the object: the one with the method, the one that hides the
  name, one below that adds nothing, one that overrides the method with the
  word virtual or without it, and one below that;
- the handle: of each class above the object, and of an interface class.
The expected output comes from a walk up the list of classes. Illegal: a class
that is not abstract and hides a pure virtual method.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "proc"
PREFIX = "hidden_virtual_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: the declaration, a statement that uses the member through handle h, and
# the expression that shows it.
MEMBERS = {
    "int": ("int say;", "{h}.say = 3;", "{h}.say", "3"),
    "queue": ("int say[$];", "{h}.say.push_back(4);", "{h}.say.size()", "1"),
    "static": ("static int say;", "{h}.say = 5;", "{h}.say", "5"),
    "constant": ("localparam int say = 6;", "", "hidden::say", "6"),
    "type": ("typedef byte say;", "", "$bits(hidden::say)", "8"),
    "rand": ("rand bit [3:0] say;", "void'({h}.randomize() with {{ say == 7; }});", "{h}.say",
             "7"),
    "array": ("int say[2];", "{h}.say[1] = 8;", "{h}.say[1]", "8"),
    "handle": ("base say;", "{h}.say = null;", "{h}.say == null", "1"),
}
# name: the declaration of a method with the body for a class, and a call.
METHODS = {
    "function": ("function int say(int n); return {k} * 100 + n; endfunction",
                 "$display(\"{label} %0d\", {h}.say({n}));"),
    "task": ("task say(int n); #1 result = {k} * 100 + n; endtask",
             "{h}.say({n}); $display(\"{label} %0d\", result);"),
    "output": ("function void say(int n, output int r); r = {k} * 100 + n; endfunction",
               "{h}.say({n}, result); $display(\"{label} %0d\", result);"),
}
PURE = {"function": "pure virtual function int say(int n);",
        "task": "pure virtual task say(int n);",
        "output": "pure virtual function void say(int n, output int r);"}
# The classes from the top: the name, and what it declares with the name.
CLASSES = ["base", "hidden", "below", "again", "last"]
OWN = {"base": 1, "again": 4, "last": 5}


def body(member, method, word):
    declared, use, shown, value = MEMBERS[member]
    text, call = METHODS[method]
    lines = ["module top;", "  int result;", "  interface class speaker;", f"    {PURE[method]}",
             "  endclass"]
    for i, name in enumerate(CLASSES):
        head = "class base implements speaker;" if i == 0 else f"class {name} extends {CLASSES[i - 1]};"
        lines.append(f"  {head}")
        if name == "hidden":
            lines.append(f"    {declared}")
        elif name in OWN:
            virtual = "virtual " if name == "base" or word else ""
            lines.append(f"    {virtual}{text.replace('{k}', str(OWN[name]))}")
        lines.append("  endclass")
    lines += [f"  {name} o_{name} = new;" for name in CLASSES]
    lines += ["  base h_base;", "  again h_again;", "  speaker h_speaker;", "  initial begin"]
    expected = []
    for i, name in enumerate(CLASSES):
        runs = next(OWN[c] for c in reversed(CLASSES[:i + 1]) if c in OWN)
        for k, handle in enumerate(("base", "speaker", "again")):
            if handle == "again" and i < CLASSES.index("again"):
                continue
            n = 10 * i + k
            label = f"{name} by {handle}"
            lines.append(f"    h_{handle} = o_{name}; "
                         + call.format(h=f"h_{handle}", n=n, label=label))
            expected.append(f"{label} {runs * 100 + n}")
    for name in ("hidden", "below"):
        if use:
            lines.append(f"    {use.format(h=f'o_{name}')}")
        lines.append(f"    $display(\"member of {name} %0d\", {shown.format(h=f'o_{name}')});")
        expected.append(f"member of {name} {value}")
    return [*lines, "  end", "endmodule"], expected


def header(name, title, clauses, extra, kind="simulation"):
    return ["/*", f":name: {PREFIX}{name}", f":description: {title}", ":tags: proc classes",
            f":type: {kind}", f":lrm: 1800-2023 {clauses}", ":issue: 316", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_hidden_virtual_matrix.py@{VERSION}", ":top_module: top", *extra,
            "*/", "// Generated by tools/gen_hidden_virtual_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for member in MEMBERS:
        for method in METHODS:
            for word in (True, False):
                name = f"{member}_{method}_{'virtual' if word else 'plain'}"
                code, expected = body(member, method, word)
                title = (f"a member with the name of a virtual {method} above it, declared as: "
                         f"{MEMBERS[member][0]}")
                out[f"{PREFIX}{name}.sv"] = "\n".join(
                    header(name, title, "8.14 8.20 8.26", [f":expected_stdout: @{PREFIX}{name}"
                                                           ".expected"]) + code) + "\n"
                out[f"{PREFIX}{name}.expected"] = "\n".join(expected) + "\n"
    for member in ("int", "static", "type"):
        why = "a class that is not abstract has to implement each pure virtual method (8.21)"
        declared = MEMBERS[member][0]
        code = ["module top;", "  virtual class base;", "    pure virtual function int say(int n);",
                "  endclass", "  class hidden extends base;", f"    {declared}", "  endclass",
                "  hidden o = new;", "endmodule"]
        name = f"illegal_pure_{member}"
        text = header(name, f"illegal: {why}", "8.21", [f":should_fail_because: {why}",
                                                        ":expected_error: @"], "elaboration") + code
        line = text.index(f"    {declared}") + 1
        column = text[line - 1].index("say") + 1
        text[text.index(":expected_error: @")] = (
            f":expected_error: {line}:{column}: error: class 'hidden' is not abstract and does not "
            "implement the pure virtual method 'say'")
        out[f"{PREFIX}{name}.sv"] = "\n".join(text) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")} if SUITE.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = SUITE / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(SUITE / name)
        if not args.check:
            (SUITE / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
