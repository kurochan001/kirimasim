#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate calls through modports that bind by name or use defaults (25.7, #80).

25.7 lets a modport import a subroutine by its name alone, except when a
call through the modport binds arguments by name or uses a default
argument value: then the import is a full prototype, which names the
arguments and gives each default the call uses. slang ee345d42 accepted
such calls through an import by name, and through a prototype that lacks
the names or the default; the pinned slang patch for #80 reports them.
gen_modport_prototype_default_matrix.py covers which default a full
prototype gives (#120).

The interface's function sum(a, b = 3) returns a * 10 + b and its task
add(v = 1) adds v to total. Its modports import them by name, with full
prototypes giving the defaults 5 and 7, with full prototypes giving no
defaults, and with prototypes whose arguments are unnamed.
Axes: the modport and the form of the call (all arguments by position, an
argument omitted, an empty argument, all by name, one by name and one
omitted, the task without parentheses), through an interface port of the
modport in an initial procedure, and through such a port named
hierarchically from the parent module; and for an omitted argument through
the import by name (illegal) and the full prototype (legal), how the call
reaches the subroutine (an interface port of the modport, a generic port
connected to the modport, an element of an array of such ports, a virtual
interface of the modport; named hierarchically from outside the module that
has it: the port of an instance, of an instance in a generate block, of an
element of an array of instances, an element of an array port of an
instance, the port of an interface instance, and a port reached through
another interface port) and the container (an initial procedure, an
automatic task, a function, a fork branch, and for the virtual interface a
class method and a package function). A call that names the port
hierarchically goes through the port's modport as well (25.5, 25.7); the
slang fork patch that finds the modport import for such calls is needed
for those rows. Legal tests print what the call returns. The expected
values below follow from 25.7, 25.5, 23.6 and 13.5, independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "modport_call_arguments_"
VERSION = 1

INTERFACE = """interface bus;
  int total = 0;
  function automatic int sum(int a, int b = 3); return a * 10 + b; endfunction
  task automatic add(input int v = 1); total += v; endtask
  modport by_name (input total, import sum, import add);
  modport full (input total, import function int sum(int a, int b = 5),
                import task add(input int v = 7));
  modport no_default (input total, import function int sum(int a, int b),
                      import task add(input int v));
  modport unnamed (input total, import function int sum(int, int), import task add(input int));
endinterface"""
MODPORTS = {"by_name": "imports by name", "full": "has full prototypes with defaults",
            "no_default": "has full prototypes without defaults",
            "unnamed": "has prototypes with unnamed arguments"}


def default_error(sub, arg, modport):
    return (f"argument '{arg}' of '{sub}' uses its default value, which must be given by a "
            f"prototype in modport '{modport}'")


def named_error(sub, modport):
    return (f"binding the arguments of '{sub}' by name through modport '{modport}' requires a "
            "prototype in the modport that names its arguments")


# tag, description, call (R is the receiver), result per modport: a value, or
# ("default"|"named", ...) for the error expected
FORMS = [
    ("positional", "all arguments by position", "R.sum(4, 6)",
     {"by_name": 46, "full": 46, "no_default": 46, "unnamed": 46}),
    ("omitted", "an argument omitted", "R.sum(4)",
     {"by_name": "default", "full": 45, "no_default": "default", "unnamed": "default"}),
    ("empty", "an empty argument", "R.sum(4, )",
     {"by_name": "default", "full": 45, "no_default": "default", "unnamed": "default"}),
    ("named", "all arguments by name", "R.sum(.a(4), .b(6))",
     {"by_name": "named", "full": 46, "no_default": 46, "unnamed": "named"}),
    ("named_omitted", "one argument by name and one omitted", "R.sum(.a(4))",
     {"by_name": "named", "full": 45, "no_default": "default", "unnamed": "named"}),
    ("task", "the task called without parentheses", "R.add",
     {"by_name": "default", "full": 7, "no_default": "default", "unnamed": "default"}),
]
# tag, description, port declaration (None: a virtual interface), connection, receiver
PATHS = [
    ("port", "an interface port of the modport", "bus.M p", "b", "p"),
    ("generic", "a generic interface port connected to the modport", "interface p", "b.M", "p"),
    ("array", "an element of an array of interface ports of the modport", "bus.M ps [2]", "ba",
     "ps[1]"),
    ("vif", "a virtual interface of the modport", None, None, "v"),
]
# Ports named hierarchically. tag, description, the declarations that hold the port, the
# items of top that make them, the receiver, and where the calls are: in top, or in module
# user, which reaches the port through its own interface port r.
HOLDER = ["module holder (bus.M p);", "endmodule"]
RELAY = ["interface relay (bus.M p);", "endinterface"]
OUTSIDE = [
    ("outside_port", "the interface port of the modport of an instance, named from its parent",
     HOLDER, ["holder u (b);"], "u.p", "top"),
    ("outside_generate", "the interface port of the modport of an instance in a generate block",
     HOLDER, ["if (1) begin : g", "  holder u (b);", "end"], "g.u.p", "top"),
    ("outside_instance_array", "the interface port of the modport of an element of an array of "
     "instances", HOLDER, ["holder arr [1:0] (b);"], "arr[1].p", "top"),
    ("outside_port_array", "an element of an array of interface ports of the modport of an "
     "instance", ["module holder (bus.M ps [2]);", "endmodule"], ["holder u (ba);"], "u.ps[1]",
     "top"),
    ("outside_interface_port", "the interface port of the modport of an interface instance",
     RELAY, ["relay o (b);"], "o.p", "top"),
    ("nested_port", "the interface port of the modport of an interface reached through an "
     "interface port", RELAY, ["relay o (b);", "user u (o);"], "r.p", "user"),
]
CONTAINERS = {"initial": "an initial procedure", "task": "an automatic task",
              "function": "a function", "fork": "a fork branch", "class": "a class method",
              "package": "a package function"}


def body(container, receiver, call, label, vif):
    """The lines that make and print the call; v is assigned b first for a virtual interface."""
    show = f'$display("{label} %0d", {call});'
    if call.endswith(".add"):
        show = f'{call}; $display("{label} %0d", {receiver}.total);'
    first = "v = b; " if vif else ""
    if container == "initial":
        return [], [f"  initial begin {first}{show} end"]
    if container == "task":
        return [], ["  task automatic run();", f"    {show}", "  endtask",
                    f"  initial begin {first}run(); end"]
    if container == "function":
        return [], ["  function automatic int get();", f"    return {call};", "  endfunction",
                    f'  initial begin {first}$display("{label} %0d", get()); end']
    if container == "fork":
        return [], [f"  initial begin {first}fork begin {show} end join end"]
    if container == "class":
        return (["class holder;", "  virtual bus.M v;", "  function int get();",
                 f"    return {call};", "  endfunction", "endclass"],
                ["  holder h;",
                 f'  initial begin h = new; h.v = b; $display("{label} %0d", h.get()); end'])
    return (["package calls;", "  function automatic int get(virtual bus.M v);",
             f"    return {call};", "  endfunction", "endpackage"],
            [f'  initial begin v = b; $display("{label} %0d", calls::get(v)); end'])


def test(modport, form, path, container):
    ftag, fdesc, call_form, results = form
    if len(path) == 6:
        ptag, pdesc, holder, placed, receiver, where = path
        decl = conn = ""
    else:
        ptag, pdesc, decl, conn, receiver = path
    result = results[modport]
    error = isinstance(result, str)
    name = f"{PREFIX}{modport}_{ftag}_{ptag}_{container}"
    description = (f"{fdesc} in a call through {pdesc}, whose modport {MODPORTS[modport]}, in "
                   f"{CONTAINERS[container]}")
    lines = ["/*", f":name: {name}", f":description: {description} (#80)",
             ":tags: hierarchy interfaces modports subroutines",
             f":type: {'elaboration' if error else 'simulation'}",
             ":lrm: 1800-2023 25.7 13.5" + (" 25.5 23.6" if len(path) == 6 else ""),
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 80", f":generator: gen_modport_call_arguments_matrix.py@{VERSION}",
             ":top_module: top"]
    if error:
        lines += [f":should_fail_because: {fdesc} in a call through modport {modport}, which "
                  f"{MODPORTS[modport]}", ":expected_error: {where}"]
    else:
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
    lines += ["*/", "// Generated by tools/gen_modport_call_arguments_matrix.py; edit the generator.",
              INTERFACE]
    call = call_form.replace("R", receiver)
    before, code = body(container, receiver, call, ftag, decl is None)
    lines += [row.replace("bus.M", f"bus.{modport}") for row in before]
    if decl is None:
        lines += ["module top;", "  bus b ();", f"  virtual bus.{modport} v;"]
        lines += [row.replace("bus.M", f"bus.{modport}") for row in code] + ["endmodule"]
    elif len(path) == 6:
        lines += [row.replace("bus.M", f"bus.{modport}") for row in holder]
        top = ["module top;", "  bus b ();", "  bus ba [2] ();"] + [f"  {row}" for row in placed]
        if where == "user":
            lines += ["module user (relay r);"] + code + ["endmodule"] + top + ["endmodule"]
        else:
            lines += top + code + ["endmodule"]
    else:
        lines += [f"module user ({decl.replace('bus.M', f'bus.{modport}')});"] + code
        lines += ["endmodule", "module top;", "  bus b ();", "  bus ba [2] ();",
                  f"  user u ({conn.replace('M', modport)});", "endmodule"]
    text = "\n".join(lines) + "\n"
    if not error:
        return {name + ".sv": text, name + ".expected": f"{ftag} {result}\n", name + ".stderr": ""}
    rows = text.splitlines()
    sub, arg = ("add", "v") if ftag == "task" else ("sum", "b")
    line = next(i for i, row in enumerate(rows) if f"{receiver}.{sub}" in row
                and not row.startswith(":"))
    if result == "named":
        column = rows[line].index("(.a(") + 2
        message = named_error(sub, modport)
    else:
        column = rows[line].index(f"{receiver}.{sub}") + 1
        message = default_error(sub, arg, modport)
    return {name + ".sv": text.replace("{where}", f"{line + 1}:{column}: error: {message}")}


def files():
    out = {}
    for modport in MODPORTS:
        for form in FORMS:
            out.update(test(modport, form, PATHS[0], "initial"))
            out.update(test(modport, form, OUTSIDE[0], "initial"))
    omitted = FORMS[1]
    for path in PATHS + OUTSIDE:
        containers = ["initial", "task", "function", "fork"]
        if path[0] == "vif":
            containers += ["class", "package"]
        for container in containers:
            if path[0] in ("port", "outside_port") and container == "initial":
                continue
            for modport in ("by_name", "full"):
                out.update(test(modport, omitted, path, container))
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
                print(f"{name}: run tools/gen_modport_call_arguments_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
