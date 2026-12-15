#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate selects through expressions of virtual interface type (13.4.1, 25.9; #131).

  tools/gen_interface_expression_select_matrix.py           # writes the files
  tools/gen_interface_expression_select_matrix.py --check   # exit 1 if a file differs

13.4.1 lets a call of a nonvoid function be used in an expression as an
implicit variable of its return type. 25.9 makes a virtual interface a
variable that represents an interface instance, whose components are
reached with the dot once it is initialized, only in procedural code; a
modport in its type limits what may be selected (25.5, 25.10), and 25.9.1
and 25.9.2 reach the signals of a clocking block the same way. So a member
select on any expression of virtual interface type names the component of
the instance it holds, as one on a variable does. slang (ee345d42, and the
fork before its patch for #131) took the select only on a name (h.x,
q[0].x) and reported invalid-member-access on any other expression; the
patch binds the selects that follow such an expression as the selectors of
a name.

Axes: what gives the handle (a module function, an automatic function, a
class method, a static class method, a package function, a property of a
class handle that a call returns, a parenthesized variable; the legal
neighbours a variable and a queue element) x what is selected (a variable
read, a blocking write, a nonblocking write, a net read, a function call,
a task call, a clocking block's event and its input, through the modport
when there is one) x the container (a module's initial procedure, an
automatic task, a class method, a fork branch, an interface's task) x the
handle's type (no modport, a modport). Each design makes every select once
and prints what it reads; the instance reached is the one the package
variable holds, not a decoy instance of the same interface. Each function
that gives the handle counts its calls while the design counts: each of
the six accesses before the wait evaluates the expression once. Counting
stops before the wait, so that the event expression, which may be
evaluated again while it waits (9.4.2), changes nothing it reads.

The errors: a member that the modport does not list, a write to an input
of the modport, a clocking block used as a value, a member that does not
exist, and a continuous assignment from a member (25.9), through calls and
through the neighbours; they are errors with the patch too.

The expected values follow from the rules above, without kirimasim's output.
The decoy instance holds 5; the selected one 9 from time 0, then what the
writes store; its net w is x + 1; the clock rises at 5 and 15, and the
clocking block samples x with the default input skew of 1step, just before
the edge (14.3, 14.13). Members of nested interface instances and generate
blocks are left out: kirimasim reports them as unsupported through a
variable too.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "interface_expression_select_"
GENERATOR = "gen_interface_expression_select_matrix.py"
VERSION = 1

# (key, expression of virtual interface type, whether it is a counted call,
# description)
SOURCES = [
    ("module_function", "get_vif()", True, "a call of a static function of the design element"),
    ("automatic_function", "get_auto()", True, "a call of an automatic function"),
    ("class_method", "c.get()", True, "a call of a class method"),
    ("static_method", "pkg::holder::get()", True, "a call of a static class method"),
    ("package_function", "pkg::pick()", True, "a call of a package function"),
    ("returned_property", "pkg::get_cfg().vif", True,
     "a property of the class handle that a call returns"),
    ("parenthesized", "(h)", False, "a parenthesized variable"),
    ("name", "h", False, "a variable"),
    ("element", "q[0]", False, "a queue element"),
]
CONTAINERS = ("initial", "task", "class_method", "fork", "interface_method")
MODPORTS = ("none", "tb")

INTERFACE = [
    "interface bus(input logic clk);",
    "  logic [7:0] x;",
    "  logic [7:0] y;",
    "  wire [7:0] w;",
    "  assign w = x + 8'd1;",
    "  clocking cb @(posedge clk);",
    "    input x;",
    "  endclocking",
    "  modport tb(input clk, output x, input w, import get, import put, clocking cb);",
    "  function automatic logic [7:0] get();",
    "    return x;",
    "  endfunction",
    "  task automatic put(input logic [7:0] v);",
    "    x = v;",
    "  endtask",
    "endinterface",
]


def vif(modport):
    return "virtual bus" + (".tb" if modport == "tb" else "")


def package(modport):
    v = vif(modport)
    return [
        "package pkg;",
        "  virtual bus vb;",
        "  int calls;",
        "  bit counting;",
        f"  function automatic {v} pick();",
        "    if (counting) calls++;",
        "    return vb;",
        "  endfunction",
        "  class holder;",
        f"    static function {v} get();",
        "      if (counting) calls++;",
        "      return vb;",
        "    endfunction",
        "  endclass",
        "  class cfg;",
        f"    {v} vif;",
        f"    function {v} get();",
        "      if (counting) calls++;",
        "      return vif;",
        "    endfunction",
        "  endclass",
        "  cfg shared;",
        "  function automatic cfg get_cfg();",
        "    if (counting) calls++;",
        "    return shared;",
        "  endfunction",
        "endpackage",
    ]


def unit_functions(modport):
    """The functions declared in the design element that holds the access."""
    v = vif(modport)
    return [
        f"  function {v} get_vif();",
        "    if (pkg::counting) pkg::calls++;",
        "    return pkg::vb;",
        "  endfunction",
        f"  function automatic {v} get_auto();",
        "    if (pkg::counting) pkg::calls++;",
        "    return pkg::vb;",
        "  endfunction",
    ]


def access(src, modport, indent):
    """The declarations and statements of one container's accesses."""
    v = vif(modport)
    lines = [
        f"{v} h;",
        f"{v} q[$];",
        "pkg::cfg c;",
        "h = pkg::vb;",
        "q.push_back(pkg::vb);",
        "c = pkg::shared;",
        "pkg::calls = 0;",
        "pkg::counting = 1;",
        f'$display("read %0d", {src}.x);',
        f'$display("net %0d", {src}.w);',
        f'$display("function %0d", {src}.get());',
        f"{src}.x = 8'd42;",
        '$display("write %0d", top.u.x);',
        f"{src}.x <= 8'd43;",
        '#1 $display("nba %0d", top.u.x);',
        f"{src}.put(8'd44);",
        '$display("task %0d", top.u.x);',
        '$display("calls %0d", pkg::calls);',
        "pkg::counting = 0;",
        f"@({src}.cb);",
        f'$display("clocking %0d at %0t", {src}.cb.x, $time);',
        '$display("decoy %0d", top.d.x);',
    ]
    return [" " * indent + line for line in lines]


def expected(counted):
    return ["read 9", "net 10", "function 9", "write 42", "nba 43", "task 44",
            f"calls {6 if counted else 0}", "clocking 44 at 5", "decoy 5"]


def header(name, description, after, simulation):
    return ["/*", f":name: {name}", f":description: {description}",
            ":tags: hier interface virtual-interface",
            ":type: " + ("simulation" if simulation else "elaboration"),
            ":lrm: 1800-2023 13.4.1 25.9 25.9.1 25.9.2", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no", ":issue: 131",
            f":generator: {GENERATOR}@{VERSION}"] + after + [
            "*/", f"// Generated by tools/{GENERATOR}; edit the generator.",
            "`timescale 1ns/1ns"]


def run_test(source, container, modport):
    key, src, counted, what = source
    name = f"{PREFIX}{key}_{container}_{modport}"
    where = {"initial": "a module's initial procedure", "task": "an automatic task",
             "class_method": "a class method", "fork": "a fork branch",
             "interface_method": "an interface's task"}[container]
    through = " with a modport" if modport == "tb" else ""
    neighbour = "; legal without the patch too" if key in ("name", "element") else ""
    description = (f"Selects through {what}, whose type is a virtual interface{through}, in"
                   f" {where}, reach the instance it holds{neighbour} (#131)")
    prelude = ["    pkg::vb = u;", "    pkg::shared = new;", "    pkg::shared.vif = pkg::vb;",
               "    d.x = 8'd5;", "    u.x = 8'd9;", "    #1;"]
    top = ["module top;", "  logic clk = 0;", "  initial repeat (4) #5 clk = ~clk;",
           "  bus d(clk);", "  bus u(clk);"]
    if container == "interface_method":
        unit = ["interface user_if;"] + unit_functions(modport) + [
            "  task automatic run();"] + access(src, modport, 4) + ["  endtask", "endinterface"]
        top += ["  user_if ui();", "  initial begin"] + prelude + ["    ui.run();", "  end"]
        body = unit + top
    else:
        top += unit_functions(modport)
        if container == "initial":
            top += ["  initial begin"] + access(src, modport, 4)[:3] + prelude + \
                access(src, modport, 4)[3:] + ["  end"]
        elif container == "fork":
            top += ["  initial begin"] + prelude + ["    fork", "      begin"] + \
                access(src, modport, 8) + ["      end", "    join", "  end"]
        elif container == "task":
            top += ["  task automatic run();"] + access(src, modport, 4) + ["  endtask",
                    "  initial begin"] + prelude + ["    run();", "  end"]
        else:
            top += ["  class runner;", "    task run();"] + access(src, modport, 6) + [
                "    endtask", "  endclass", "  runner r;", "  initial begin"] + prelude + [
                "    r = new;", "    r.run();", "  end"]
        body = top
    lines = header(name, description, [":top_module: top", f":expected_stdout: @{name}.expected",
                                       f":expected_stderr: @{name}.stderr"], True)
    lines += INTERFACE + package(modport) + body + ["endmodule"]
    return {name + ".sv": "\n".join(lines) + "\n",
            name + ".expected": "\n".join(expected(counted)) + "\n", name + ".stderr": ""}


# (key, source key, modport, the statement or item, where slang reports the
# error: the start of the given text in the item, moved right by the given
# count, the error text, whether the item is at module level, the reason)
ERRORS = [
    ("modport_hidden", "module_function", "tb", '$display("%0d", get_vif().y);', (".y", 1),
     "cannot access 'y' via modport 'bus.tb'", False, "the modport does not list y"),
    ("modport_hidden", "class_method", "tb", '$display("%0d", c.get().y);', (".y", 1),
     "cannot access 'y' via modport 'bus.tb'", False, "the modport does not list y"),
    ("modport_hidden", "parenthesized", "tb", '$display("%0d", (h).y);', (".y", 1),
     "cannot access 'y' via modport 'bus.tb'", False, "the modport does not list y"),
    ("modport_hidden", "name", "tb", '$display("%0d", h.y);', (".y", 1),
     "cannot access 'y' via modport 'bus.tb'", False, "the modport does not list y"),
    ("input_write", "module_function", "tb", "get_vif().clk = 1'b1;", ("= ", 0),
     "cannot assign to input port 'clk'", False, "clk is an input of the modport"),
    ("input_write", "static_method", "tb", "pkg::holder::get().clk = 1'b1;", ("= ", 0),
     "cannot assign to input port 'clk'", False, "clk is an input of the modport"),
    ("clocking_value", "module_function", "none", '$display("%0d", get_vif().cb);',
     ("get_vif", 0), "'cb' cannot be used in an expression", False,
     "a clocking block is not a value"),
    ("clocking_value", "package_function", "none", '$display("%0d", pkg::pick().cb);',
     ("pkg::pick", 0), "'cb' cannot be used in an expression", False,
     "a clocking block is not a value"),
    ("unknown_member", "module_function", "none", '$display("%0d", get_vif().nope);', (".nope", 0),
     "could not resolve hierarchical path name 'nope'", False, "the interface has no nope"),
    ("unknown_member", "returned_property", "none",
     '$display("%0d", pkg::get_cfg().vif.nope);', (".nope", 0),
     "could not resolve hierarchical path name 'nope'", False, "the interface has no nope"),
    ("continuous", "module_function", "none", "assign z = get_vif().x;", ("get_vif", 0),
     "cannot refer to an element or member of a dynamic type outside of a procedural context",
     True, "a component of a virtual interface is used in a continuous assignment"),
    ("continuous", "package_function", "none", "assign z = pkg::pick().x;", ("pkg::pick", 0),
     "cannot refer to an element or member of a dynamic type outside of a procedural context",
     True, "a component of a virtual interface is used in a continuous assignment"),
    ("continuous", "name", "none", "assign z = h.x;", ("h.x", 0),
     "cannot refer to an element or member of a dynamic type outside of a procedural context",
     True, "a component of a virtual interface is used in a continuous assignment"),
]


def error_test(kind, source, modport, item, at, text, module_level, reason):
    name = f"{PREFIX}illegal_{kind}_{source}"
    v = vif(modport)
    body = ["module top;", "  logic clk = 0;", "  bus u(clk);", f"  {v} h;",
            "  logic [7:0] z;"] + unit_functions(modport)
    if module_level:
        body += [f"  {item}"]
        line_text = f"  {item}"
    body += ["  initial begin", "    pkg::cfg c;", "    pkg::vb = u;", "    h = u;",
             "    c = new;"]
    if not module_level:
        body += [f"    {item}"]
        line_text = f"    {item}"
    body += ["  end", "endmodule"]
    what = next(s[3] for s in SOURCES if s[0] == source)
    pre = header(name, f"Illegal: {reason}, through {what} (#131)",
                 [f":should_fail_because: {reason}", ":expected_error: @"], False)
    lines = pre + INTERFACE + package(modport) + body
    line = lines.index(line_text) + 1
    column = line_text.rindex(at[0]) + 1 + at[1]
    lines[pre.index(":expected_error: @")] = f":expected_error: {line}:{column}: error: {text}"
    return {name + ".sv": "\n".join(lines) + "\n"}


def files():
    result = {}
    for source in SOURCES:
        for container in CONTAINERS:
            for modport in MODPORTS:
                result.update(run_test(source, container, modport))
    for error in ERRORS:
        result.update(error_test(*error))
    return result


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
