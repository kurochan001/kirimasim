#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Real numbers as arguments of a system task that an application defines (IEEE 1800-2023
37.17, 37.42): each type of 6.12, as every form that has a value, read and written."""
import math
import sys

import vpi_designs

# The form: its text, its value, its type in VPI, and whether VPI writes it.
FORMS = [("v", 2.5, "variable", True), ("list[1]", 4.5, "vpiVarSelect", True),
         ("list[i]", 0.5, "vpiVarSelect", True), ("held.m", 1.25, "variable", True),
         ("obj.p", -1.5, "variable", True), ("queue[0]", 6.5, "vpiVarSelect", True),
         ("P", 5.5, "vpiParameter", False), ("v * 2", 14.5, "vpiOperation", False),
         ("f()", 8.5, "vpiFuncCall", False)]
VARIABLES = {"real": "vpiRealVar", "realtime": "vpiRealVar", "shortreal": "vpiShortRealVar"}


def row(kind, value, written):
    rounded = int(math.floor(abs(value) + 0.5)) * (1 if value > 0 else -1)
    return f'{kind} {value:g} {rounded} "{value:g}" {value:g} {"written" if written else "refused"}'


def design(kind):
    lines = []
    for _, value, shown, written in FORMS:
        lines.append(row(VARIABLES[kind] if shown == "variable" else shown, value, written))
    lines += ["7.25 7.25 7.25 7.25 7.25 7.25", row(VARIABLES[kind], 9.5, True), "7.25"]
    return f"""class c; {kind} p = -1.5; endclass
module top;
  parameter {kind} P = 5.5;
  {kind} v = 2.5, list[2] = '{{0.5, 4.5}}, queue[$] = '{{6.5}};
  struct {{ {kind} m; }} held = '{{1.25}};
  c obj = new;
  int i = 0;
  function automatic {kind} f(); return 8.5; endfunction
  task automatic within_;
    {kind} own = 9.5;
    $reals(own);
    $display("%g", own);
  endtask
  initial begin
    $reals({', '.join(form for form, *_ in FORMS[:7])});
    $reals(v * 2, f());
    $display("%g %g %g %g %g %g", v, list[1], list[0], held.m, obj.p, queue[0]);
    within_();
  end
endmodule
""", lines


if __name__ == "__main__":
    sys.exit(vpi_designs.main(__doc__, "real_arguments", {kind: design(kind) for kind in VARIABLES}))
