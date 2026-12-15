#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate calls through virtual interfaces that take default arguments (13.5.3, 25.9).

A call through a virtual interface calls the subroutine of the instance
the handle holds (25.9), and 13.5.3 evaluates a default argument each
time the call is made, in the scope of the subroutine's declaration: the
instance called. A default that names a variable of the interface, or
calls a function of it, reads that instance's state.

The interface declares a function and a task for each kind of default:
a parameter of the interface, a variable of the interface, and a call
of a function of the interface that reads the variable. Two instances
hold different values; each test calls through a handle to one and then
to the other, so that a value read in the wrong instance, or in none,
shows. Axes: where the handle is (a module variable used in an initial
procedure, a class property used in a class method, an element of an
array used in an automatic task, an argument of a function, which calls
only the functions, and an argument of an automatic task); without a
modport, and with a modport whose import prototypes repeat the defaults
of the declarations (25.7 asks for full prototypes when a call through a
modport uses a default); the variable's default reached by an omitted
argument, by binding the other one by name, and by an empty argument.
Legal neighbours that read no state: the parameter's default, which is
the same in every instance of the type, and an argument given.

The expected values below follow from 13.5.3 and 25.9, independently of
SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "interface_handle_default_"
VERSION = 1

W = 5
TOTALS = {"a": 3, "b": 7}
INTERFACE = f"""interface bus #(parameter int W = {W});
  int total;
  function automatic int level(); return total * 10; endfunction
  function automatic int fp(int x, int k = W); return x + k; endfunction
  function automatic int fv(int x, int k = total); return x + k; endfunction
  function automatic int fc(int x, int k = level()); return x + k; endfunction
  task automatic tp(output int r, input int k = W); r = 100 + k; endtask
  task automatic tv(output int r, input int k = total); r = 100 + k; endtask
  task automatic tc(output int r, input int k = level()); r = 100 + k; endtask{{modport}}
endinterface"""
MODPORT = """
  modport tb (import function int fp(int x, int k = W),
              import function int fv(int x, int k = total),
              import function int fc(int x, int k = level()),
              import task tp(output int r, input int k = W),
              import task tv(output int r, input int k = total),
              import task tc(output int r, input int k = level()));"""
PLACES = {
    "module": "a module variable, in an initial procedure",
    "class": "a class property, in a class method",
    "array": "an element of an array, in an automatic task",
    "function_argument": "an argument of a function",
    "task_argument": "an argument of an automatic task",
}
MODPORTS = ("none", "tb")


def calls(h, tag, tasks):
    """The calls through handle expression h, and the lines they print for
    the instance whose total is TOTALS[tag]."""
    t = TOTALS[tag]
    lines = [f'$display("{tag} functions %0d %0d %0d %0d %0d %0d", {h}.fp(1), {h}.fv(1), '
             f"{h}.fv(.x(1)), {h}.fv(1, ), {h}.fc(1), {h}.fv(1, 2));"]
    expected = [f"{tag} functions {1 + W} {1 + t} {1 + t} {1 + t} {1 + 10 * t} 3"]
    if tasks:
        lines += [f"{h}.tp(r1);", f"{h}.tv(r2);", f"{h}.tc(r3);",
                  f'$display("{tag} tasks %0d %0d %0d", r1, r2, r3);']
        expected += [f"{tag} tasks {100 + W} {100 + t} {100 + 10 * t}"]
    return lines, expected


def design(place, modport):
    vif = "virtual bus" + (".tb" if modport != "none" else "")
    units = [INTERFACE.replace("{modport}", MODPORT if modport != "none" else "")]
    top = ["module top;", "  bus a ();", "  bus b ();"]
    setup = ["a.total = 3;", "b.total = 7;"]
    expected = []
    if place == "module":
        body = []
        for tag in TOTALS:
            lines, out = calls("v", tag, True)
            body += [f"v = {tag};"] + lines
            expected += out
        top += [f"  {vif} v;", "  int r1, r2, r3;", "  initial begin"]
        top += [f"    {s}" for s in setup + body] + ["  end"]
    elif place == "class":
        lines, _ = calls("v", "a", True)
        units.append("\n".join(
            ["class user;", f"  {vif} v;", "  string name;", "  int r1, r2, r3;",
             f"  function new({vif} v, string name); this.v = v; this.name = name; endfunction",
             "  task run();"] + [f"    {s}" for s in fix_name(lines)] + ["  endtask",
                                                                        "endclass"]))
        for tag in TOTALS:
            expected += calls("v", tag, True)[1]
        top += ["  user u;", "  initial begin"]
        top += [f"    {s}" for s in setup]
        top += [f'    u = new({tag}, "{tag}");\n    u.run();' for tag in TOTALS] + ["  end"]
    elif place == "array":
        body = []
        for index, tag in enumerate(TOTALS):
            lines, out = calls(f"vs[{index}]", tag, True)
            body += lines
            expected += out
        top += [f"  {vif} vs [2];", "  task automatic run();", "    int r1, r2, r3;"]
        top += [f"    {s}" for s in body] + ["  endtask", "  initial begin"]
        top += [f"    {s}" for s in setup + ["vs[0] = a;", "vs[1] = b;", "run();"]] + ["  end"]
    else:
        tasks = place == "task_argument"
        lines, _ = calls("v", "a", tasks)
        opening = (f"  task automatic run({vif} v, string name);" if tasks else
                   f"  function automatic void run({vif} v, string name);")
        top += [opening] + (["    int r1, r2, r3;"] if tasks else [])
        top += [f"    {s}" for s in fix_name(lines)]
        top += ["  endtask" if tasks else "  endfunction", "  initial begin"]
        top += [f"    {s}" for s in setup] + [f'    run({tag}, "{tag}");' for tag in TOTALS]
        top += ["  end"]
        for tag in TOTALS:
            expected += calls("v", tag, tasks)[1]
    units.append("\n".join(top + ["endmodule"]))
    return units, expected


def fix_name(lines):
    """Print the instance's name from the string `name` in place of the tag."""
    out = []
    for s in lines:
        if s.startswith('$display("a '):
            s = s.replace('$display("a ', '$display("%s ', 1).replace('", ', '", name, ', 1)
        out.append(s)
    return out


def files():
    out = {}
    comment = "// Generated by tools/gen_interface_handle_default_matrix.py; edit the generator."
    for place, where in PLACES.items():
        for modport in MODPORTS:
            name = f"{PREFIX}{place}_{modport}"
            units, expected = design(place, modport)
            through = "without a modport" if modport == "none" else "through a modport"
            lrm = "13.5.3 25.9" + (" 25.5 25.7" if modport != "none" else "")
            lines = ["/*", f":name: {name}",
                     f":description: default arguments of calls through a virtual interface "
                     f"{through}, the handle being {where}",
                     ":tags: hier interface virtual subroutines", ":type: simulation",
                     f":lrm: 1800-2023 {lrm}", ":oracle: spec", ":spec_check: ai",
                     ":fourstate: no", ":nondeterministic: no", ":issue: 247",
                     f":generator: gen_interface_handle_default_matrix.py@{VERSION}", ":top_module: top",
                     f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr",
                     "*/", comment] + units
            out[name + ".sv"] = "\n".join(lines) + "\n"
            out[name + ".expected"] = "\n".join(expected) + "\n"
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
                print(f"{name}: run tools/gen_interface_handle_default_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
