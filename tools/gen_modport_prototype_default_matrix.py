#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate calls that take default arguments from a modport prototype (25.7, #120).

25.7 says that a default argument value needed in a call through a modport
shall be specified in the modport's import prototype, and that when both
the prototype and the subroutine's declaration give one, the prototype's
is used. slang ee345d42 used the declaration's default, and rejected a
call that omits an argument only the prototype gives a default for; the
pinned slang patch for #120 binds such calls with the prototype's
defaults. 13.5.3 evaluates a default each time the call is made, in the
scope of the declaration: here the interface instance called.

The interface's subroutines give each argument a different default in the
declaration and in the prototype of modport mp: a constant, none in the
declaration and an expression of a parameter of the interface in the
prototype, a variable of the interface in the prototype, and the default
of a task. Axes: the form of the call (a positional argument omitted, an
argument bound by name, an empty positional argument, every argument
given, a task called with and without parentheses); how the call reaches
the subroutine (an interface port of the modport, a generic interface port
connected to the modport, an element of an array of such ports, a port
connected to an interface instance inside another interface, a virtual
interface of the modport; and a port of the modport named hierarchically
from outside the module that has it: the port of an instance, of an
instance in a generate block, of an element of an array of instances, an
element of an array port of an instance, the port of an interface
instance, and a port reached through another interface port); the
container (an initial procedure, an automatic task, a function, a fork
branch, and for the virtual interface a class method and a package
function). A call that names the port hierarchically goes through the
port's modport as well (25.5, 25.7); the slang fork patch that finds the
modport import for such calls is needed for those rows. Legal
neighbours, the same with or without the patch: calls through the
interface instance and through a virtual interface without a modport,
which take the declaration's defaults. Illegal neighbours: a call that
omits an argument for which neither the prototype nor the declaration
gives a default, through a port and through a port named hierarchically.

Not covered: a default that names a variable of the interface, through
the virtual interface of the modport; gen_interface_handle_default_matrix.py
covers such defaults through virtual interfaces. Calls through a modport
that imports by name only and rely on the declaration's default are
illegal (25.7); gen_modport_call_arguments_matrix.py covers them (#80).
The expected values below follow from 25.7, 25.5, 23.6 and 13.5.3,
independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "modport_prototype_default_"
VERSION = 2

INTERFACE = """interface bus #(parameter int W = 100);
  int total = 0;
  function automatic int scale(int x, int k = 3); return x * k; endfunction
  function automatic int offset(int x, int k); return x + k; endfunction
  function automatic int bump(int x, int k = -1); return x + k; endfunction
  task automatic add(input int v = 1); total += v; endtask
  modport mp (input total,
              import function int scale(int x, int k = 10),
              import function int offset(int x, int k = W + 1),
              import function int bump(int x, int k = total),
              import task add(input int v = 100));{extra}
endinterface"""
# The type of each virtual interface spelling.
VIF = {"vif": "virtual bus #(.W(1000)).mp", "vif_plain": "virtual bus #(.W(1000))"}
# name: (through modport mp, the receiver, the user module's port or None
# when top calls, the instances of top, the connection of the user)
SPELLINGS = {
    "port": (True, "p", "bus.mp p", "bus #(.W(1000)) b ();", "b"),
    "generic": (True, "p", "interface p", "bus #(.W(1000)) b ();", "b.mp"),
    "port_array": (True, "ps[1]", "bus.mp ps [2]", "bus #(.W(1000)) b [2] ();", "b"),
    "nested": (True, "p", "bus.mp p", "outer o ();", "o.sub"),
    "vif": (True, "v", None, "bus #(.W(1000)) b ();", None),
    "instance": (False, "b", None, "bus #(.W(1000)) b ();", None),
    "vif_plain": (False, "v", None, "bus #(.W(1000)) b ();", None),
}
# Ports of modport mp named hierarchically. name: (the receiver, the declarations that hold
# the port, the items of top that make them, whether the instances of bus are an array,
# whether the calls are in module user, which reaches the port through its port r)
HOLDER = ["module holder (bus.mp p);", "endmodule"]
RELAY = ["interface relay (bus.mp p);", "endinterface"]
OUTSIDE = {
    "outside_port": ("u.p", HOLDER, ["holder u (b);"], False, False),
    "outside_generate": ("g.u.p", HOLDER, ["if (1) begin : g", "  holder u (b);", "end"], False,
                         False),
    "outside_instance_array": ("arr[1].p", HOLDER, ["holder arr [1:0] (b);"], False, False),
    "outside_port_array": ("u.ps[1]", ["module holder (bus.mp ps [2]);", "endmodule"],
                           ["holder u (b);"], True, False),
    "outside_interface_port": ("o.p", RELAY, ["relay o (b);"], False, False),
    "nested_port": ("r.p", RELAY, ["relay o (b);", "user u (o);"], False, True),
}
CONTAINERS = ("initial", "task", "function", "fork", "class_method", "package_function")
OUTER = """interface outer;
  bus #(.W(1000)) sub ();
endinterface"""


def body(spelling, container):
    """The calls and their expected lines."""
    modport, r = (True, OUTSIDE[spelling][0]) if spelling in OUTSIDE else SPELLINGS[spelling][:2]
    # A default naming a variable of the interface, through a virtual
    # interface of the modport: left out (see the docstring).
    variable = not (modport and spelling == "vif")
    tasks = container not in ("function", "package_function")
    k, v = (10, 100) if modport else (3, 1)
    calls = [(f'$display("positional %0d", {r}.scale(4));', f"positional {4 * k}"),
             (f'$display("named %0d", {r}.scale(.x(4)));', f"named {4 * k}"),
             (f'$display("empty %0d", {r}.scale(4, ));', f"empty {4 * k}"),
             (f'$display("explicit %0d", {r}.scale(4, 5));', "explicit 20")]
    if modport:
        calls.append((f'$display("parameter %0d", {r}.offset(3));', "parameter 1004"))
    if variable:
        calls.append((f'$display("variable %0d", {r}.bump(1));',
                      f"variable {1 + 0 if modport else 0}"))
    if tasks:
        calls += [(f"{r}.add;", None), (f"{r}.add();", None),
                  (f'$display("task %0d", {r}.total);', f"task {2 * v}")]
        if variable:
            calls.append((f'$display("variable %0d", {r}.bump(.x(1)));',
                          f"variable {1 + 2 * v if modport else 0}"))
    return [c for c, _ in calls], [e for _, e in calls if e is not None]


def wrap(container, statements, setup, vif):
    """The declarations outside the modules for the container, and the
    module items (indented from the item's level) that hold and start the
    calls."""
    inner = [f"  {s}" for s in statements]
    start = [f"  {s}" for s in setup]
    if container == "initial":
        return [], ["initial begin"] + start + inner + ["end"]
    if container == "fork":
        return [], (["initial begin"] + start + ["  fork begin"] + [f"  {s}" for s in inner] +
                    ["  end join", "end"])
    if container in ("task", "function"):
        opening = "task automatic run();" if container == "task" else \
            "function automatic void run();"
        closing = "endtask" if container == "task" else "endfunction"
        return [], [opening] + inner + [closing, "initial begin"] + start + ["  run();", "end"]
    if container == "class_method":
        unit = ["class driver;", f"  {vif} v;",
                f"  function new({vif} v); this.v = v; endfunction", "  task run();"]
        unit += [f"  {s}" for s in inner] + ["  endtask", "endclass"]
        return unit, ["driver d;", "initial begin", "  d = new(b);", "  d.run();", "end"]
    unit = ["package calls;", f"  function automatic void run({vif} v);"]
    unit += [f"  {s}" for s in inner] + ["  endfunction", "endpackage"]
    return unit, ["initial calls::run(b);"]


def design(spelling, container, statements):
    if spelling in OUTSIDE:
        _, holder, placed, array, in_user = OUTSIDE[spelling]
        _, items = wrap(container, statements, [], None)
        units = [INTERFACE.replace("{extra}", ""), "\n".join(holder)]
        top = ["module top;", f"  bus #(.W(1000)) b{' [2]' if array else ''} ();"]
        top += [f"  {row}" for row in placed]
        if in_user:
            units.append("\n".join(["module user (relay r);"] + [f"  {item}" for item in items] +
                                   ["endmodule"]))
        else:
            top += [f"  {item}" for item in items]
        return units + ["\n".join(top + ["endmodule"])]
    modport, _, port, instances, connection = SPELLINGS[spelling]
    units = [INTERFACE.replace("{extra}", "")]
    if spelling == "nested":
        units.append(OUTER)
    vif = VIF.get(spelling)
    unit, items = wrap(container, statements, ["v = b;"] if vif else [], vif)
    if unit:
        units.append("\n".join(unit))
    top = ["module top;", f"  {instances}"]
    if vif and not unit:
        top.append(f"  {vif} v;")
    if port is None:
        top += [f"  {item}" for item in items]
    else:
        units.append("\n".join([f"module user ({port});"] + [f"  {item}" for item in items] +
                               ["endmodule"]))
        top.append(f"  user u ({connection});")
    units.append("\n".join(top + ["endmodule"]))
    return units


def header(name, description, lrm, kind):
    return ["/*", f":name: {name}", f":description: {description} (#120)",
            ":tags: hier interface modport subroutines", f":type: {kind}",
            f":lrm: 1800-2023 {lrm}", ":oracle: spec", ":spec_check: ai", ":fourstate: no",
            ":nondeterministic: no", ":issue: 120",
            f":generator: gen_modport_prototype_default_matrix.py@{VERSION}",
            ":top_module: top"]


WHERE = {"port": "an interface port of the modport",
         "generic": "a generic interface port connected to the modport",
         "port_array": "an element of an array of interface ports of the modport",
         "nested": "an interface port connected to an instance inside another interface",
         "vif": "a virtual interface of the modport",
         "instance": "the interface instance, without a modport",
         "vif_plain": "a virtual interface without a modport",
         "outside_port": "the interface port of the modport of an instance, named from its "
                         "parent",
         "outside_generate": "the interface port of the modport of an instance in a generate "
                             "block",
         "outside_instance_array": "the interface port of the modport of an element of an "
                                   "array of instances",
         "outside_port_array": "an element of an array of interface ports of the modport of "
                               "an instance",
         "outside_interface_port": "the interface port of the modport of an interface "
                                   "instance",
         "nested_port": "the interface port of the modport of an interface reached through "
                        "an interface port"}
# tag, the user's port or None, the instances of top, the connection, the receiver
ERRORS = [
    ("port", "bus.nd q", "bus #(.W(1000)) b ();", "b", "q"),
    ("instance", None, "bus #(.W(1000)) b ();", None, "b"),
    ("vif", None, "bus #(.W(1000)) b ();\n  virtual bus #(.W(1000)).nd v;", None, "v"),
    ("outside_port", None, "bus #(.W(1000)) b ();\n  holder u (b);", None, "u.q"),
]


def files():
    out = {}
    comment = "// Generated by tools/gen_modport_prototype_default_matrix.py; edit the generator."
    for spelling, (modport, *_rest) in list(SPELLINGS.items()) + [(s, (True,)) for s in OUTSIDE]:
        for container in CONTAINERS:
            if container in ("class_method", "package_function") and \
                    not spelling.startswith("vif"):
                continue
            name = f"{PREFIX}{spelling}_{container}"
            statements, expected = body(spelling, container)
            source = "modport prototype" if modport else "declaration"
            lrm = "13.5.3 25.3 25.5 25.7" + (" 25.9" if spelling.startswith("vif") else "") + \
                (" 23.6" if spelling in OUTSIDE else "")
            lines = header(name, f"default arguments of the {source} in calls through "
                           f"{WHERE[spelling]}, in {container.replace('_', ' ')}", lrm,
                           "simulation")
            lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr",
                      "*/", comment] + design(spelling, container, statements)
            out[name + ".sv"] = "\n".join(lines) + "\n"
            out[name + ".expected"] = "\n".join(expected) + "\n"
            out[name + ".stderr"] = ""
    nd = "\n  modport nd (import function int offset(int x, int k));"
    for spelling, port, instances, connection, r in ERRORS:
        name = f"{PREFIX}illegal_{spelling}_no_default"
        why = (f"a call through {WHERE[spelling].replace('of the modport', 'of modport nd')} "
               "omits an argument for which neither the prototype nor the declaration gives a "
               "default")
        lines = header(name, f"illegal: {why}", "13.5.3 25.5 25.7" +
                       (" 25.9" if spelling == "vif" else "") +
                       (" 23.6" if spelling in OUTSIDE else ""), "elaboration")
        lines += [f":should_fail_because: {why}", ":expected_error: {where}", "*/", comment,
                  INTERFACE.replace("{extra}", nd)]
        if spelling in OUTSIDE:
            lines.append("module holder (bus.nd q);\nendmodule")
        call = f'initial $display("%0d", {r}.offset(3));'
        top = ["module top;", f"  {instances}"]
        if port is None:
            top.append(f"  {call}" if spelling != "vif" else
                       f'  initial begin v = b; $display("%0d", v.offset(3)); end')
        else:
            lines.append("\n".join([f"module user ({port});", f"  {call}", "endmodule"]))
            top.append(f"  user u ({connection});")
        lines.append("\n".join(top + ["endmodule"]))
        text = "\n".join(lines) + "\n"
        rows = text.splitlines()
        line = next(i for i, row in enumerate(rows) if f"{r}.offset(3)" in row)
        where = (f"{line + 1}:{rows[line].index(f'{r}.offset(3)') + 1}: error: too few arguments "
                 "for 'offset'; expected 2 but 1 were provided")
        out[name + ".sv"] = text.replace("{where}", where)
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
                print(f"{name}: run tools/gen_modport_prototype_default_matrix.py",
                      file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
