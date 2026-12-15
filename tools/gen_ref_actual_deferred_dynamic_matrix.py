#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate dynamic elements passed by reference in deferred actions (16.4, #82).

16.4 says that a subroutine called in the action of a deferred assertion
shall not get automatic or dynamic variables as actual arguments of its ref
or const ref formals, since the action runs later, when they may be gone.
slang ee345d42 checked automatic variables only; the pinned slang patch for
#82 also rejects elements of dynamic arrays, queues and associative arrays,
and members of such elements.

Axes: the element (of a dynamic array, a queue and an associative array, a
member of an element); the deferred assertion (assert #0, assert final,
assume #0, cover #0) and the action (pass, else); the formal (const ref,
ref); the container (an initial procedure, an automatic task, a function, a
class method on a static queue property, a package function). An automatic
variable stays an error, as before. The legal neighbours run: a static
variable, a member of a static structure and of a fixed-size array element
by reference, an element passed by value, an element of a fixed-size array
indexed by a dynamic element, and a static class property. A deferred
assertion written as a module item is left out: the simulator does not
support it yet. The expected values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "ref_actual_deferred_dynamic"
GENERATOR = "gen_ref_actual_deferred_dynamic_matrix.py"
VERSION = 1
DYNAMIC = ("cannot pass an element of a dynamic array, queue, or associative array to 'ref'"
           " argument '{}' in a deferred assertion action")
AUTOMATIC = ("cannot pass automatic variable '{}' to 'ref' argument '{}' in a deferred assertion"
             " action")
PEEK = ["  function automatic void peek(const ref int x);",
        '    $display("ref %0d", x);',
        "  endfunction"]

# tag: (description, reason, design lines, the call, message)
ERRORS = {
    "observed_dynamic_array": (
        "the pass action of assert #0 passes an element of a dynamic array to const ref",
        "d[1] is an element of the dynamic array d",
        ["module top;", "  logic a = 1'b1;", "  int d [];"] + PEEK + [
         "  initial begin",
         "    d = new[2];",
         "    d[1] = 5;",
         "    assert #0 (a) peek(d[1]);",
         "  end",
         "endmodule"],
        "peek(d[1])", DYNAMIC.format("x")),
    "final_queue": (
        "the pass action of assert final passes an element of a queue to const ref",
        "q[0] is an element of the queue q",
        ["module top;", "  logic a = 1'b1;", "  int q [$];"] + PEEK + [
         "  initial begin",
         "    q.push_back(6);",
         "    assert final (a) peek(q[0]);",
         "  end",
         "endmodule"],
        "peek(q[0])", DYNAMIC.format("x")),
    "else_associative": (
        "the else action of assert #0 passes an element of an associative array to const ref",
        "aa[1] is an element of the associative array aa",
        ["module top;", "  logic a = 1'b1;", "  int aa [int];"] + PEEK + [
         "  initial begin",
         "    aa[1] = 8;",
         "    assert #0 (!a) else peek(aa[1]);",
         "  end",
         "endmodule"],
        "peek(aa[1])", DYNAMIC.format("x")),
    "assume_member_task": (
        "assume #0 in an automatic task passes a member of a dynamic array element to const ref",
        "sd[0].m is a member of sd[0], an element of the dynamic array sd",
        ["module top;", "  logic a = 1'b1;", "  typedef struct { int m; } st_t;", "  st_t sd [];"]
        + PEEK + [
         "  task automatic check();",
         "    sd = new[1];",
         "    assume #0 (a) peek(sd[0].m);",
         "  endtask",
         "  initial check();",
         "endmodule"],
        "peek(sd[0].m)", DYNAMIC.format("x")),
    "cover_function": (
        "cover #0 in a function passes an element of a queue to const ref",
        "q[0] is an element of the queue q",
        ["module top;", "  logic a = 1'b1;", "  int q [$];"] + PEEK + [
         "  function automatic void check();",
         "    q.push_back(2);",
         "    cover #0 (a) peek(q[0]);",
         "  endfunction",
         "  initial check();",
         "endmodule"],
        "peek(q[0])", DYNAMIC.format("x")),
    "ref_formal": (
        "the pass action of assert #0 passes an element of a dynamic array to ref",
        "d[0] is an element of the dynamic array d",
        ["module top;", "  logic a = 1'b1;", "  int d [];",
         "  function automatic void bump(ref int x);",
         "    x = x + 1;",
         "  endfunction",
         "  initial begin",
         "    d = new[1];",
         "    assert #0 (a) bump(d[0]);",
         "  end",
         "endmodule"],
        "bump(d[0])", DYNAMIC.format("x")),
    "class_static_queue": (
        "a class method passes an element of a static queue property to const ref",
        "sq[0] is an element of the queue sq",
        ["class holder;",
         "  static int sq [$];",
         "  static function void peek(const ref int x);",
         '    $display("ref %0d", x);',
         "  endfunction",
         "  function void check();",
         "    sq.push_back(3);",
         "    assert #0 (1) peek(sq[0]);",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         "    h.check();",
         "  end",
         "endmodule"],
        "peek(sq[0])", DYNAMIC.format("x")),
    "package_function": (
        "a package function passes an element of a dynamic array of the package to const ref",
        "pd[0] is an element of the dynamic array pd",
        ["package holder_p;",
         "  int pd [];",
         "  function automatic void peek(const ref int x);",
         '    $display("ref %0d", x);',
         "  endfunction",
         "  function automatic void check();",
         "    pd = new[1];",
         "    assert #0 (1) peek(pd[0]);",
         "  endfunction",
         "endpackage",
         "module top;",
         "  initial holder_p::check();",
         "endmodule"],
        "peek(pd[0])", DYNAMIC.format("x")),
    "automatic_variable": (
        "an automatic task passes its automatic variable to const ref, which stays an error",
        "v is an automatic variable",
        ["module top;", "  logic a = 1'b1;"] + PEEK + [
         "  task automatic check();",
         "    int v = 3;",
         "    assert #0 (a) peek(v);",
         "  endtask",
         "  initial check();",
         "endmodule"],
        "peek(v)", AUTOMATIC.format("v", "x")),
}

# tag: (description, design lines, expected stdout lines)
LEGAL = {
    "static_variable": (
        "the pass action of assert #0 passes a static variable to const ref",
        ["module top;", "  logic a = 1'b1;", "  int s = 1;"] + PEEK + [
         "  initial assert #0 (a) peek(s);",
         "endmodule"],
        ["ref 1"]),
    "element_by_value": (
        "the pass action of assert #0 passes an element of a dynamic array by value",
        ["module top;", "  logic a = 1'b1;", "  int d [];",
         "  function automatic void show(input int v);",
         '    $display("in %0d", v);',
         "  endfunction",
         "  initial begin",
         "    d = new[2];",
         "    d[0] = 7;",
         "    assert #0 (a) show(d[0]);",
         "  end",
         "endmodule"],
        ["in 7"]),
    "fixed_element_dynamic_index": (
        "the pass action of assert #0 passes a fixed-size array element with a dynamic index",
        ["module top;", "  logic a = 1'b1;", "  int d [];", "  int fa [2] = '{3, 4};"] + PEEK + [
         "  initial begin",
         "    d = new[1];",
         "    d[0] = 1;",
         "    assert #0 (a) peek(fa[d[0]]);",
         "  end",
         "endmodule"],
        ["ref 4"]),
    "static_struct_member": (
        "the pass action of assert #0 passes a member of a static structure to const ref",
        ["module top;", "  logic a = 1'b1;", "  typedef struct { int m; } st_t;", "  st_t ss;"]
        + PEEK + [
         "  initial begin",
         "    ss.m = 8;",
         "    assert #0 (a) peek(ss.m);",
         "  end",
         "endmodule"],
        ["ref 8"]),
    "fixed_element_member_task": (
        "assume #0 in an automatic task passes a member of a fixed-size array element to const ref",
        ["module top;", "  logic a = 1'b1;", "  typedef struct { int m; } st_t;", "  st_t sf [2];"]
        + PEEK + [
         "  task automatic check();",
         "    sf[1].m = 4;",
         "    assume #0 (a) peek(sf[1].m);",
         "  endtask",
         "  initial check();",
         "endmodule"],
        ["ref 4"]),
    "class_static_property": (
        "a class method passes a static scalar property to const ref",
        ["class holder;",
         "  static int count = 6;",
         "  static function void peek(const ref int x);",
         '    $display("ref %0d", x);',
         "  endfunction",
         "  function void check();",
         "    assert #0 (1) peek(count);",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         "    h.check();",
         "  end",
         "endmodule"],
        ["ref 6"]),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (16.4)",
             ":tags: proc assert", f":type: {kind}", ":lrm: 1800-2023 16.4",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 82", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, design, call, message) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        marked = next(line for line in design if call in line)
        # The error is at the actual argument of the call.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.index(call) + call.index("(") + 2
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {message}"]
        out[name + ".sv"] = "\n".join(header(name, description, "elaboration", extra)
                                      + design) + "\n"
    for tag, (description, design, stdout) in LEGAL.items():
        name = f"{PREFIX}_legal_{tag}"
        extra = [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
        out[name + ".sv"] = "\n".join(header(name, description, "simulation", extra)
                                      + design) + "\n"
        out[name + ".expected"] = "\n".join(stdout) + "\n"
        out[name + ".stderr"] = ""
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
