#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The reference objects of ref ports in VPI (IEEE 1800-2023 37.15): what each stands for, by
the kind of what is connected; the parts of one in statements; what uses one; and the drivers,
the loads and the ports of the variable, which the uses through a ref port are among (37.17)."""
import sys

import vpi_designs

# The type of the port, its connection, what it stands for, and the typespec.
CONNECTED = {
    "whole": ("logic [2:0]", "v", "vpiReg v", "vpiLogicTypespec"),
    "element": ("int", "list[1]", "vpiIntVar list[1]", "vpiIntTypespec"),
    "member": ("byte", "held.b", "vpiByteVar b", "vpiByteTypespec"),
    "array": ("int", "list", "vpiRegArray list", "vpiArrayTypespec"),
    "all": ("pair", "held", "vpiStructVar held", "vpiStructTypespec"),
    "ev": ("event", "e", "vpiNamedEvent e", "vpiEventTypespec"),
    "one": ("event", "es[1]", "vpiNamedEvent es[1]", "vpiEventTypespec"),
    "text": ("string", "s", "vpiStringVar s", "vpiStringTypespec"),
}
VALUES = {"whole": "3 value 2", "element": "32 value 1", "member": "8 value 7",
          "text": "2 value hi"}
TYPES = "package types; typedef struct { byte b; logic [3:0] n; } pair; endpackage\n"
VARIABLES = ("  logic [2:0] v = 2; int list[3]; pair held; event e, es[2]; "
             "string s = \"hi\"; int i = 1; logic [3:0] row[2];\n")


def port_names():
    """37.10, 37.14: each port belongs to its own instance, even with a shared actual."""
    text = """interface bus; logic v; modport read(input v); endinterface
module leaf(input logic a, bus i, bus.read m, interface g, ref int r); endmodule
module top;
  bus b(); int n;
  leaf u(0, b, b, b, n);
  leaf w(1, b, b, b, n);
  initial $port_names("top.u", "top.w");
endmodule
"""
    return text, [f"top.{instance}.{name} parent 1 instance 1"
                  for instance in ("u", "w") for name in ("a", "i", "m", "g", "r")]


def ports():
    declared = ", ".join(f"ref {t} {name}{'[3]' if name == 'array' else ''}"
                         for name, (t, *_) in CONNECTED.items())
    given = ", ".join(f".{name}({c})" for name, (_, c, *_) in CONNECTED.items())
    passed = ", ".join(f".{name}({name})" for name in CONNECTED)
    text = f"""{TYPES}module leaf import types::*; ({declared}); endmodule
module around import types::*; ({declared}); leaf inner({passed}); endmodule
module top; import types::*;
{VARIABLES}  around u({given});
  initial begin held = '{{7, 12}}; list[1] = 1; #1 $ports("top.u", "top.u.inner"); end
endmodule
"""
    lines = []
    for scope in ("top.u", "top.u.inner"):
        for name, (_, _, actual, spec) in CONNECTED.items():
            reference = f"vpiRefObj {name} ({scope}.{name}) -> {actual}"
            # A connection is an expression as the source has it.
            written = f"vpiVarSelect {actual.split()[1]}" if actual.endswith("]") else actual
            above = f"vpiRefObj {name} (top.u.{name}) -> {actual}"
            outside = written if scope == "top.u" else above
            lines += [f"low {reference}", f"high {outside}",
                      f"port {name}, {spec}, declared 1, generic -1, direction 1"
                      + (f", size {VALUES[name]}" if name in VALUES else "")]
    return text, lines


def parts():
    text = f"""{TYPES}module child import types::*; (ref logic [2:0] r, ref int a[3], ref pair p,
    ref logic [3:0] w); int k;
  initial begin
    r = 1; r[1] = 0; r[2:1] = 3; a[2] = 4; a[k] = 5; p.b = 6; p.n[3] = 1; w[k] = 1;
  end
endmodule
module top; import types::*;
{VARIABLES}  child u(v, list, held, row[1]);
  initial #1 $names("top.u");
endmodule
"""
    whole = {"r": "vpiReg v", "a": "vpiRegArray list", "p": "vpiStructVar held",
             "w": "vpiReg row[1]"}

    def reference(name, actual, full=True):
        return f"vpiRefObj {name} ({f'top.u.{name}' if full else '-'}) -> {actual}"
    of = {name: reference(name, actual) for name, actual in whole.items()}
    member = reference("p.n", "vpiReg n")
    return text, [f"{of['r']} of none", f"{reference('r[1]', 'vpiRegBit v[1]')} of {of['r']}",
                  f"{reference('r[2:1]', 'vpiPartSelect -')} of {of['r']}",
                  f"{reference('a[2]', 'vpiIntVar list[2]')} of {of['a']}",
                  f"{reference('a[k]', 'vpiVarSelect list[k]', False)} of {of['a']}",
                  f"{reference('p.b', 'vpiByteVar b')} of {of['p']}",
                  f"{reference('p.n[3]', 'vpiRegBit n[3]')} of {member}",
                  f"{reference('w[k]', 'vpiBitSelect row[1][k]', False)} of {of['w']}"]


def uses():
    text = """module leaf(ref int x, input int y); assign x = 1; endmodule
module maker(output int o); assign o = 2; endmodule
module child(ref int r, ref int never, ref int listed, ref int made, ref int beyond);
  wire [31:0] out; int k;
  assign out = r + 1;
  initial k = r;
  leaf inner(r, listed);
  maker below({beyond, made});
endmodule
module top; int a, b, c[2], d, e; child u(a, b, c[1], d, e);
  initial $uses("top.u"); initial $met("top.a", "top.b", "top.d", "top.e");
endmodule
"""
    return text, ["r use vpiContAssign vpiAssignment vpiPort:x ports vpiPort:r below vpiPort:x",
                  "never use ports vpiPort:never below",
                  "listed use vpiPort:y ports vpiPort:listed below vpiPort:y",
                  "made use vpiPort:o ports vpiPort:made below vpiPort:o",
                  "beyond use vpiPort:o ports vpiPort:beyond below vpiPort:o",
                  "a drivers vpiContAssign loads vpiContAssign ports vpiPort:r vpiPort:x",
                  "b drivers loads ports vpiPort:never",
                  "d drivers vpiPort:o loads ports vpiPort:made",
                  "e drivers loads ports vpiPort:beyond"]


def interfaces():
    text = """interface bus; logic d; modport m(input d); endinterface
module leaf(interface g, bus.m limited); endmodule
module child(bus b, bus.m m, ref logic r); leaf inner(b, m); endmodule
module top; bus one(); child u(one, one, one.d); initial $uses("top.u", "top.u.inner"); endmodule
"""
    return text, ["b use vpiPort:g ports vpiPort:b below vpiPort:g",
                  "m use vpiPort:limited ports vpiPort:m below vpiPort:limited",
                  "r use ports vpiPort:r below", "g use ports vpiPort:g below",
                  "limited use ports vpiPort:limited below"]


# The declared range of an array of interfaces and that of the port that takes it.
RANGES = ("2", "1:0", "0:1", "1:2", "2:1", "-1:0")


def bounds(written):
    left, _, right = written.partition(":")
    return (int(left), int(right)) if right else (0, int(left) - 1)


def indices(left, right):
    return range(left, right + 1) if left <= right else range(left, right - 1, -1)


def arrays():
    """37.11, 37.15: the ports that take one array of interfaces have the array itself as their
    actual object, whichever their own range is, and those that take one part of it have one."""
    declared, given, ports, lines, first = [], [], [], [], {}

    def taken(scope, port, name, left, right, elements, named, view="bus"):
        array = first.setdefault(name, f"{scope}.{port}")
        lines.append(f"{scope}.{port} of {view} vpiInterfaceArray {name} (top.{name}) in top size "
                     f"{len(elements)} [{left}:{right}] named {named} as {array}:"
                     + "".join(f" top.{e}" for e in elements))

    for i, written in enumerate(RANGES):
        declared.append(f"bus s{i}[{written}]();")
        for j, own in enumerate(RANGES):
            ports.append(f"bus p{i}_{j}[{own}]")
            given.append(f"s{i}")
            taken("top.u", f"p{i}_{j}", f"s{i}", *bounds(written),
                  [f"s{i}[{k}]" for k in indices(*bounds(written))], 1)
    declared += ["bus four[4]();", "bus down[4:1]();", "bus grid[2][3:1]();"]
    whole = [("four", 0, 3, [f"four[{k}]" for k in range(4)], 1),
             ("grid", 0, 1, [f"grid[{i}][{k}]" for i in range(2) for k in (3, 2, 1)], 1)]
    parts = [("four[1:2]", 1, 2, ["four[1]", "four[2]"], 0),
             ("four[2:3]", 2, 3, ["four[2]", "four[3]"], 0),
             ("down[3:2]", 3, 2, ["down[3]", "down[2]"], 0),
             ("grid[1]", 3, 1, ["grid[1][3]", "grid[1][2]", "grid[1][1]"], 0)]
    forms = {"grid": "[0:1][3]", "grid[1]": "[3]", "four": "[4]"}
    for kind, view, written in (("bus", "bus", "bus"), ("any", "bus", "interface"),
                                ("view", "m", "bus.m")):
        for n, (name, *shape) in enumerate(whole + parts):
            # Two ports with one range, and one with the other direction.
            for m, own in enumerate((forms.get(name, "[2]"),) * 2 + (("[1:0]",) if name not in forms
                                                                    else ())):
                ports.append(f"{written} {kind}{n}_{m}{own}")
                given.append(name)
                taken("top.u", f"{kind}{n}_{m}", name, *shape, view=view)
    # Ports of one name in two instances, and the ports below them.
    declared += ["bus x[2](), y[2]();", "around one(x, y);", "around two(y, x);",
                 "watcher other(x);"]
    for scope, pair in (("top.one", "xy"), ("top.two", "yx")):
        for at, port in ((scope, "ab"), (f"{scope}.inner", "ba")):
            for own, name in zip(port, pair if port == "ab" else pair[::-1]):
                taken(at, own, name, 0, 1, [f"{name}[0]", f"{name}[1]"], 1)
    taken("top.other", "a", "x", 0, 1, ["x[0]", "x[1]"], 1)
    text = f"""interface bus; logic d; modport m(input d); endinterface
module child({", ".join(ports)}); endmodule
module leaf(bus b[2:1], bus a[2]); endmodule
module around(bus a[2], bus b[1:0]); leaf inner(b, a); endmodule
program watcher(bus a[2]); endprogram
module top;
  {" ".join(declared)}
  child u({", ".join(given)});
  initial $arrays("top.u", "top.one", "top.one.inner", "top.two", "top.two.inner", "top.other");
endmodule
"""
    return text, lines


def values():
    text = """module child(ref int r, ref int a[2]); initial #2 r = r + 1; endmodule
module top; int v = 3, list[2] = '{7, 8}; child u(v, list);
  initial begin #1 $watch("top.u"); #2 v = 9; #1 $display("v %0d", v); end
endmodule
"""
    return text, ["changed to 5", "element vpiIntVar list[1] value 8", "changed to 6",
                  "changed to 9", "v 9"]


def owners(unit, shared):
    """A port and its parts belong to the instance that declares it. Even ports
    that share an actual have distinct declarations and distinct uses below."""
    text = f"""{unit} leaf(ref logic [3:0] x); end{unit}
{unit} middle(ref logic [3:0] a, b);
  leaf one(a), two(a), other(b);
  initial #1 $owners(a, a[0], b, b[0]);
end{unit}
module top;
  logic [3:0] x = 1, y = 2;
  middle u(x, {'x' if shared else 'y'});
endmodule
"""
    module = "top.u" if unit == "module" else "top"
    lines = []
    for port, children in (("a", "top.u.one top.u.two"), ("b", "top.u.other")):
        for part in ("", "[0]"):
            lines.append(f"{port}{part} top.u top.u {module} top.u.{port} ports vpiPort:{port} "
                         f"{children}")
    return text, lines


def signals(view):
    """The same variable is a reference through a port and itself within its interface."""
    text = f"""interface bus;
  logic [2:0] v = 5;
  wire n = v[0];
  modport read(input v, n);
  initial #1 $bindings(v);
endinterface
module child({view} s);
  initial #2 $bindings(s.v, s.v[1], s.n);
endmodule
module top;
  bus b();
  child u(b);
endmodule
"""
    return text, ["vpiReg top.b.v value 5",
                  "vpiRefObj top.u.s.v -> top.b.v vpiLogicTypespec top.u.s value 5",
                  "vpiRefObj top.u.s.v[1] -> top.b.v[1] vpiLogicTypespec top.u.s.v value 0",
                  "vpiRefObj top.u.s.n -> top.b.n vpiLogicTypespec top.u.s value 1"]


def formals(routine, unit):
    """Each binding lasts only for that call. An element has a value but
    cannot give the whole array as its actual."""
    result = "void " if routine == "function" else ""
    text = f"""{unit} middle;
  int a = 3, b = 41, items[2];
  {routine} automatic {result}update(ref int x);
    ++x;
    $bindings(x);
  end{routine}
  initial begin
    items[1] = 15;
    update(a); update(items[1]); update(b);
    $display("%0d %0d %0d", a, items[1], b);
  end
end{unit}
module top; middle u(); endmodule
"""
    actuals = [("top.u.a", 4), ("top.u.items[1]", 16), ("top.u.b", 42)]
    return text, [f"vpiRefObj top.u.update.x -> {name} vpiIntTypespec top.u.update "
                  f"declared - value {value}" for name, value in actuals] + ["4 16 42"]


def indexed_formals():
    """37.15, 38.19: use the current binding for ascending and descending ranges."""
    text = """module top;
  int n = 10, words[2] = '{20, 30}, grid[5:4][-2:0], i = 1;
  task automatic bump(ref int x, input int row, input int col);
    if (row == -1) $indexed(x, "top.n");
    else if (row == 0) $indexed(x, "top.words", col);
    else $indexed(x, "top.grid", row, col);
  endtask
  initial begin
    bump(n, -1, 0); bump(words[0], 0, 0); bump(words[i], 0, i); bump(n, -1, 0);
    bump(grid[5][-2], 5, -2); bump(grid[4][-i], 4, -i); bump(grid[4][-1], 4, -1);
    $display("%0d %0d %0d %0d %0d", n, words[0], words[1], grid[5][-2], grid[4][-1]);
  end
endmodule
"""
    names = ["n", "words[0]", "words[1]", "n", "grid[5][-2]", "grid[4][-1]", "grid[4][-1]"]
    return text, [f"vpiRefObj top.{name} same 1" for name in names] + ["12 21 31 1 2"]


def directions(routine, explicit):
    # 37.13, details 1 and 3. The direction of an I/O declaration can
    # differ from the argument passing mode of a virtual interface.
    result = "void " if routine == "function" else ""
    text = f"""interface link_bus;
  logic data;
  modport reader(input data);
endinterface
module sink(link_bus b); endmodule
module monitor(link_bus.reader r); endmodule
module holder(ref logic x); endmodule
module top;
  link_bus bus();
  logic value;
  sink plain(bus);
  monitor view(bus);
  holder byref(value);
  {routine} automatic {result}send({"input " if explicit else ""}virtual link_bus dst, input int code);
    $directions;
  end{routine}
  initial send(bus, 1);
endmodule
"""
    return text, ["top.plain b 0 -1", "top.view r 0 -1", "top.byref x 0 6",
                  "top.send dst 1 -1", "top.send code 0 1"]


def arguments():
    text = """module child(ref logic [7:0] r, ref int e, ref logic [7:0] m[2]);
  initial begin $argument(r); $argument(e); $argument(r[3:0]); $argument(m[1]); end
endmodule
module top; logic [7:0] v = 5, w[2] = '{6, 7}; int list[2] = '{3, 4}; child u(v, list[1], w);
  initial #1 $display("%0d %0d %0d", v, list[1], w[1]);
endmodule
"""
    return text, ["argument vpiRefObj r (top.u.r) -> vpiReg v size 8 value 5 then 9",
                  "argument vpiRefObj e (top.u.e) -> vpiIntVar list[1] size 32 value 4 then 9",
                  "argument vpiRefObj r[3:0] (top.u.r[3:0]) -> vpiPartSelect - size 4 value 9"
                  " then 9",
                  "argument vpiRefObj m[1] (top.u.m[1]) -> vpiReg w[1] size 8 value 7 then 9",
                  "9 9 9"]


if __name__ == "__main__":
    sys.exit(vpi_designs.main(__doc__, "references", {
        "ports": ports(), "parts": parts(), "uses": uses(), "interfaces": interfaces(),
        "arrays": arrays(), "port_names": port_names(),
        "values": values(), "arguments": arguments(), "indexed_formals": indexed_formals(),
        **{f"directions_{routine}_{explicit}": directions(routine, explicit)
           for routine in ("task", "function") for explicit in (False, True)},
        **{f"signals_{view}": signals(view) for view in ("bus", "interface", "bus.read")},
        **{f"formals_{routine}_{unit}": formals(routine, unit)
           for routine in ("task", "function") for unit in ("module", "interface")},
        **{f"owners_{unit}_{shared}": owners(unit, shared)
           for unit in ("module", "interface") for shared in (False, True)}}))
