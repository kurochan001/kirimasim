#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the interface methods that modules define (25.7;
TEST_SUITE.md, "Mechanism matrix").

  tools/gen_extern_method_matrix.py           # writes the files
  tools/gen_extern_method_matrix.py --check   # exit 1 if a file differs

The rule (1800-2023 25.7, 25.7.3, 25.7.4): a task or function that an
interface declares extern, or that a modport exports, is defined by a module
connected to the interface, as `task port.name`. A call through the interface
runs that definition in its module, with the default arguments of the
prototype. A call of an `extern forkjoin` task runs the definitions of all
modules as the branches of a fork-join. A modport that imports such a
method must give its full prototype (25.7).

The axes: the method (a function, a task that does not wait, one that waits,
an `extern forkjoin` task of two modules) x how the interface declares it
and the module defines it x how the call names it; the method x the form of
its arguments; and, for a function, the place of the call. The name-only imports are
elaboration errors. The other tests run the calls.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "extern_method_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 2

# The keyword and result; whether the declaration has forkjoin; the body with
# the port P, where n is the input and m the output.
METHODS = {
    "function": ("function int", False, "P.hits += 1; return n * 2 + k;"),
    "task": ("task", False, "P.hits += 1; m = n * 2 + k;"),
    "waiting": ("task", False, "#2 P.hits += 1; m = n * 2 + k;"),
    "forkjoin": ("task", True, "#D P.hits += D; if (D == 2) P.last = n * 2 + k;"),
}
METHOD = {"function": "A function", "task": "A task that does not wait",
          "waiting": "A task that waits", "forkjoin": "An extern forkjoin task of two modules"}
# The interface's declaration of the method, the port of the module, and
# where the module has the definition.
DECLARED = {
    "extern": ("extern {f}{k} act({a});", "bus P", "{d}"),
    "extern_exported": ("extern {f}{k} act({a}); modport out(ref hits, last, export act);",
                        "bus.out P", "{d}"),
    "exported": ("modport out(ref hits, last, export {k} act({a}));", "bus.out P", "{d}"),
    "generic": ("extern {f}{k} act({a});", "interface P", "{d}"),
    "generated": ("extern {f}{k} act({a});", "bus P", "if (D > 0) begin : g {d} end"),
}
HOW = {"extern": "declared extern", "extern_exported": "declared extern and exported by name",
       "exported": "that only the export of a modport declares",
       "generic": "defined through a generic interface port",
       "generated": "defined in a generate block"}
# Declarations in the caller, or a module of its own, and the name called.
CALLS = {
    "instance": "the interface instance", "port": "an interface port",
    "import": "a modport that imports its name", "prototype": "a modport that imports its prototype",
    "virtual": "a virtual interface", "virtual_modport": "a virtual interface with a modport",
    "inside": "its name in the interface", "definer": "the module that defines it",
}
ARGUMENTS = {
    # The formal argument; declarations; two rounds of (before, actual, shown
    # after, expected value); what the body does.
    "string": ("input string x, output string y", "string y;", '"ab"', "y", "%s", "abab",
               "y = {x, x};"),
    "structure": ("input pair_t x, output pair_t y", "pair_t y;", "'{3, \"q\"}", "y.a, y.s",
                  "%0d %s", "4 qq", "y = '{x.a + 1, {x.s, x.s}};"),
    "array": ("input int x[3], output int y[3]", "int y[3];", "'{1, 2, 3}", "y[0], y[2]",
              "%0d %0d", "3 1", "foreach (x[i]) y[i] = x[2 - i];"),
    "queue": ("input int x[$], output int y[$]", "int y[$];", "{5, 6}", "y.size(), y[0]",
              "%0d %0d", "3 5", "y = x; y.push_back(7);"),
    "real": ("input real x, output real y", "real y;", "1.5", "y", "%0.2f", "3.00", "y = 2.0 * x;"),
    "class": ("input item x, output item y", "item y;", "made", "y.n", "%0d", "10",
              "y = new; y.n = x.n + 1;"),
    "unknown": ("input logic [3:0] x, output logic [3:0] y", "logic [3:0] y;", "4'b1x0z", "y", "%b",
                "z0x1", "y = {<<{x}};"),
    "inout": ("inout int y", "int y = 4;", None, "y", "%0d", "9", "y = y + 5;"),
    "ref": ("ref int y", "int y = 4;", None, "y", "%0d", "12", "y = y * 3;"),
    "default": ("output int y, input int x = 6", "int y;", None, "y", "%0d", "36", "y = x * x;"),
    "named": ("input int a, input int b, output int y", "int y;", ".b(2), .y(Y), .a(9)", "y", "%0d",
              "7", "y = a - b;"),
}
ARGUMENT = {"string": "string arguments", "structure": "unpacked structures as arguments",
            "array": "fixed arrays as arguments", "queue": "queues as arguments",
            "real": "real arguments", "class": "class handles as arguments",
            "unknown": "arguments with x and z bits", "inout": "an inout argument",
            "ref": "a ref argument", "default": "the default argument of its prototype",
            "named": "arguments by name"}
# Where a function is called: the lines of the module, and the lines printed.
# b.sum(x) is x + k, and k is a variable of the module that defines it.
PLACES = {
    "assign": ("  assign y = b.sum(x);\n  initial begin x = 1; #1 show(); x = 5; #1 show(); end",
               ["11", "15"]),
    "always_comb": ("  always_comb y = b.sum(x);\n"
                    "  initial begin x = 1; #1 show(); d.k = 20; #1 show(); x = 2; #1 show(); end",
                    ["11", "21", "22"]),
    "always_star": ("  always @* y = b.sum(x);\n"
                    "  initial begin x = 1; #1 show(); d.k = 20; #1 show(); x = 2; #1 show(); end",
                    ["11", "11", "22"]),
    "event": ("  always @(b.sum(x)) begin y = $time; show(); end\n"
              "  initial begin #1 x = 1; #1 x = 2; #1 x = 2; #1 x = 3; end", ["1", "2", "4"]),
    "wait": ("  initial begin wait (b.sum(x) == 13) y = $time; show(); end\n"
             "  initial begin #1 x = 1; #1 x = 3; end", ["2"]),
    "function": ("  function int twice(int n); return 2 * b.sum(n); endfunction\n"
                 "  initial begin y = twice(b.sum(1)); show(); end", ["42"]),
    "nonblocking": ("  initial begin x = 3; y <= b.sum(x); x = 4; #1 show(); end", ["13"]),
    "final": ("  initial x = 7;\n  final begin y = b.sum(x); show(); end", ["17"]),
    "monitor": ("  initial begin $monitor(\"%0d\", b.sum(x)); #1 x = 1; #1 x = 2; #1 x = 2; end",
                ["10", "11", "12"]),
    "condition": ("  initial begin for (x = 0; b.sum(x) < 13; x++) y = x; show(); end", ["2"]),
    "operand": ("  initial begin y = int'(x != 0 && b.count() > 0); y = d.k; show();\n"
                "    x = 1; y = int'(x != 0 && b.count() > 0); y = d.k; show(); end", ["10", "11"]),
    "recursion": ("  initial begin y = b.fact(5); show(); end", ["120"]),
}
PLACE = {"assign": "a continuous assignment", "always_comb": "always_comb, whose sensitivity has "
         "what the definition reads", "always_star": "always @*, whose sensitivity has only the "
         "arguments", "event": "an event expression", "wait": "a wait",
         "function": "another function and in its own argument",
         "nonblocking": "a nonblocking assignment", "final": "a final procedure",
         "monitor": "$monitor", "condition": "the condition of a loop",
         "operand": "an operand that is not always evaluated",
         "recursion": "its own definition"}


def called(method, how, declared):
    """The source and the expected lines."""
    keyword, forkjoin, body = METHODS[method]
    if forkjoin and (declared == "exported" or how == "definer"):
        # Only extern forkjoin allows two definitions (25.7.4); the name in a
        # module that defines the task is in cli/extern_methods.
        return None
    result = method == "function"
    arguments = "input int n" if result or forkjoin else "input int n, output int m"
    shape, port, inside = DECLARED[declared]
    imports = {"import": "act", "prototype": f"{keyword} act({arguments})",
               "virtual_modport": f"{keyword} act({arguments})"}.get(how)
    name = {"instance": "i", "port": "b", "import": "b", "prototype": "b", "definer": "P"}.get(how, "v")
    name = "act" if how == "inside" else name + ".act"

    def show(n, there):
        if result:
            return f"r = {name}({n}); {there}"
        if forkjoin:
            return f"{name}({n}); r = LAST; {there}"
        return f"{name}({n}, r); {there}"
    where = {"instance": "i", "port": "b", "import": "b", "prototype": "b", "inside": "",
             "definer": "P"}.get(how, "v")
    where += "." if where else ""
    calls = [show(n, f'$display("%0t %0d %0d", $time, r, {where}hits);').replace(
        "LAST", where + "last") for n in (3, 4)]
    start = 5 if how == "definer" else 1
    run = ["  int r;", f"  initial begin #{start}", *("    " + c for c in calls), "  end"]
    definition = f"{keyword} P.act({arguments}); {body} end{keyword.split()[0]}"
    lines = ["`timescale 1ns/1ns", "interface bus;", "  int hits, last;",
             "  " + shape.format(f="forkjoin " if forkjoin else "", k=keyword, a=arguments)]
    if imports:
        lines.append(f"  modport view(input hits, last, import {imports});")
    if how == "inside":
        lines += run
    lines += ["endinterface", f"module definer #(int D = 1)({port});", "  int k = 10;",
              "  " + inside.format(d=definition), *(run if how == "definer" else []), "endmodule"]
    if how in ("port", "import", "prototype"):
        lines += [f"module caller(bus{'' if how == 'port' else '.view'} b);", *run, "endmodule"]
    lines += ["module top;", "  bus i();", "  definer d(i);"]
    if forkjoin:
        lines.append("  definer #(2) e(i);")
    if how in ("port", "import", "prototype"):
        lines.append("  caller c(i);")
    elif how.startswith("virtual"):
        lines += [f"  virtual bus{'.view' if how.endswith('modport') else ''} v = i;", *run]
    elif how == "instance":
        lines += run
    lines.append("endmodule")
    if how == "import":
        return lines, None
    step = {"waiting": 2, "forkjoin": 2}.get(method, 0)
    hits = 3 if forkjoin else 1
    expected = [f"{start + step} 16 {hits}", f"{start + 2 * step} 18 {2 * hits}"]
    return lines, expected


def argued(method, form):
    formal, declared, given, shown, template, expected, body = ARGUMENTS[form]
    waits = "#1 " if method == "waiting" else ""
    if given is None:
        actual = "y"
    elif form == "named":
        actual = given.replace("Y", "y")
    else:
        actual = f"{given}, y"
    keyword = "function void" if method == "function" else "task"
    # Only an automatic subroutine has ref arguments (13.5.2).
    defines = keyword.replace(keyword.split()[0], keyword.split()[0] + " automatic", 1) \
        if form == "ref" else keyword
    lines = ["`timescale 1ns/1ns", "package types;", "  typedef struct { int a; string s; } pair_t;",
             "  class item; int n = 9; endclass", "  item made = new;", "endpackage",
             "import types::*;", "interface bus;",
             f"  extern {keyword} act({formal});", f"  modport view(import {keyword} act({formal}));",
             "endinterface", "module definer(bus P);",
             f"  {defines} P.act({formal.replace('= 6', '= 8')}); {waits}{body} "
             f"end{keyword.split()[0]}", "endmodule", "module caller(bus.view b);", f"  {declared}",
             f"  initial begin b.act({actual}); $display(\"{template} at %0t\", {shown}, $time); end",
             "endmodule", "module top;", "  bus i();", "  definer d(i);", "  caller c(i);", "endmodule"]
    return lines, [f"{expected} at {1 if waits else 0}"]


def placed(place):
    text, expected = PLACES[place]
    lines = ["`timescale 1ns/1ns", "interface bus;", "  extern function int sum(int n);",
             "  extern function int fact(int n);", "  extern function int count();", "endinterface",
             "module definer(bus P);", "  int k = 10;",
             "  function int P.count(); k++; return k; endfunction", "  function automatic int P.sum(int n); return n + k; endfunction",
             "  function automatic int P.fact(int n);",
             "    return n < 2 ? 1 : n * P.fact(n - 1);", "  endfunction", "endmodule",
             "module top;", "  bus b();", "  definer d(b);", "  int x, y;",
             "  function void show(); $display(\"%0d\", y); endfunction", text, "endmodule"]
    return lines, expected


def header(name, description, kind, extra):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: hier interface extern",
            f":type: {kind}", ":lrm: 1800-2023 25.7 25.7.3 25.7.4", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_extern_method_matrix.py@{VERSION}", ":top_module: top",
            *extra, "*/",
            "// Generated by tools/gen_extern_method_matrix.py; change the generator, not this file."]


def files():
    out = {}

    def add(name, description, made):
        if made is None:
            return
        lines, expected = made
        name = PREFIX + name
        if expected is None:
            # 25.7 requires a prototype at the import, even if the interface
            # already declares the method extern. Diagnose the imported name.
            kind = "elaboration"
            extra = [":issue: 468",
                     ":should_fail_because: a modport must import a module-defined method "
                     "with its full prototype", ""]
            declaration = next(s for s in lines if "import act" in s)
            line = len(header(name, description, kind, extra)) + lines.index(declaration) + 1
            column = declaration.index("act") + 1
            extra[-1] = (f":expected_error: {line}:{column}: error: the modport imports 'act', "
                         "which a module defines, by its name; such an import needs the full "
                         "prototype (IEEE 1800-2023 25.7)")
        else:
            kind = "simulation"
            extra = [f":expected_stdout: @{name}.expected"]
            out[name + ".expected"] = "\n".join(expected) + "\n"
        out[name + ".sv"] = "\n".join(header(name, description, kind, extra) + lines) + "\n"

    for method, what in METHOD.items():
        for declared, how in HOW.items():
            for call, through in CALLS.items():
                add(f"{method}_{declared}_{call}", f"{what} {how}, called through {through}",
                    called(method, call, declared))
        if method != "forkjoin":
            for form, arguments in ARGUMENT.items():
                add(f"{method}_argument_{form}", f"{what} that a module defines, with {arguments}",
                    argued(method, form))
    for place, where in PLACE.items():
        add(f"function_in_{place}", f"A function that a module defines, called in {where}",
            placed(place))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT, help=argparse.SUPPRESS)
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in args.out.glob(PREFIX + "*")} if args.out.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = args.out / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(args.out / name)
        if not args.check:
            (args.out / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.name}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
