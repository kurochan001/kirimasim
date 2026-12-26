#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Variables of type chandle in the object model of VPI (IEEE 1800-2023 37.17, 6.14): in
each container that can declare one, alone, in an array, in a queue and in a structure, by its
name and as an argument of a system task that an application defines."""
import sys

import vpi_designs

SHAPES = {"one": "chandle {}_one;", "list": "chandle {}_list[1:0];", "queue": "chandle {}_queue[$];",
          "held": "struct {{ chandle in; int n; }} {}_held;"}
PLACES = {"m": "top.", "i": "top.bus.", "p": "p::", "g": "top.gen.", "b": "top.named."}
TAIL = "scalar 0 vector 0 (VPI object has no live value binding)"
# As arguments, in the order of the call: a declared one is its object, and a part is what
# the source selects.
GIVEN = f"""vpiChandleVar top.m_one typespec vpiChandleTypespec listed 1 {TAIL}
vpiRegArray top.m_list typespec vpiArrayTypespec listed 1
  vpiChandleVar top.m_list[1] typespec vpiChandleTypespec listed 0 {TAIL}
  vpiChandleVar top.m_list[0] typespec vpiChandleTypespec listed 0 {TAIL}
vpiVarSelect top.m_list[1] typespec vpiChandleTypespec listed 0
vpiChandleVar top.m_held.in typespec vpiChandleTypespec listed 0 {{part}}
vpiVarSelect top.named.b_queue[0] typespec vpiChandleTypespec listed 0
vpiChandleVar - typespec vpiChandleTypespec listed 0 {{part}}
vpiChandleVar top.bus.i_one typespec vpiChandleTypespec listed 1 {TAIL}
vpiChandleVar p::p_one typespec vpiChandleTypespec listed 1 {TAIL}
""".replace("{part}", "scalar 0 vector 0 (VPI container value conversion is unsupported)")


def design():
    declared = {place: " ".join(shape.format(place) for shape in SHAPES.values()) for place in PLACES}
    names, lines = [], []
    for place, path in PLACES.items():
        for shape in SHAPES:
            name = f"{path}{place}_{shape}"
            names.append(name)
            if shape == "one":
                lines.append(f"vpiChandleVar {name} typespec vpiChandleTypespec listed 1 {TAIL}")
            elif shape == "held":
                lines.append(f"vpiStructVar {name} typespec vpiStructTypespec listed 1")
                names.append(name + ".in")
                lines.append(f"vpiChandleVar {name}.in typespec vpiChandleTypespec listed 0 {TAIL}")
            else:
                lines.append(f"vpiRegArray {name} typespec vpiArrayTypespec listed 1")
                if shape == "list":
                    lines += [f"  vpiChandleVar {name}[{n}] typespec vpiChandleTypespec listed 0 {TAIL}"
                              for n in (1, 0)]
                elif place == "b":
                    lines.append(f"  vpiVarSelect {name}[0] typespec vpiChandleTypespec listed 0")
    names += ["top.obj.prop", "top.missing"]
    lines += [f"vpiChandleVar - typespec vpiChandleTypespec listed 0 {TAIL}", "top.missing: none"]
    text = f"""package p; {declared['p']} endpackage
interface plain; {declared['i']} endinterface
class c; chandle prop; endclass
module top;
  {declared['m']}
  plain bus();
  c obj = new;
  if (1) begin : gen {declared['g']} end
  initial begin : named
    {declared['b']}
    b_queue.push_back(null);
    $chandles({', '.join(f'"{name}"' for name in names)});
    $chandles(m_one, m_list, m_list[1], m_held.in, b_queue[0], obj.prop, bus.i_one, p::p_one);
  end
endmodule
"""
    return text, lines + GIVEN.splitlines()


if __name__ == "__main__":
    sys.exit(vpi_designs.main(__doc__, "chandles", {"chandles": design()}))
