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


def values():
    text = """module child(ref int r, ref int a[2]); initial #2 r = r + 1; endmodule
module top; int v = 3, list[2] = '{7, 8}; child u(v, list);
  initial begin #1 $watch("top.u"); #2 v = 9; #1 $display("v %0d", v); end
endmodule
"""
    return text, ["changed to 5", "element vpiIntVar list[1] value 8", "changed to 6",
                  "changed to 9", "v 9"]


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
        "values": values(), "arguments": arguments()}))
