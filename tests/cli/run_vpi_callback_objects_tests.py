#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The callbacks that an object leads to (IEEE 1800-2023 37.80), and the callbacks of a
change of the interactive scope (38.4, 38.36.3)."""
import sys

import vpi_designs

DESIGN = """module child; task t; endtask function int f; return 0; endfunction endmodule
interface plain; endinterface
package pack; int k; endpackage
module top;
  logic [3:0] v = 0, e; logic b = 0, c = 0; wire y;
  always @(v) begin e = v + 1; end
  and g(y, b, c);
  child one(), row[1:0]();
  plain bus();
  clocking edges @(posedge b); endclocking
  class made; int k; task go; endtask endclass
  if (1) begin : gen
    initial begin : named int k; end
  end
  initial begin : named int k; end
  initial fork : fork_ int k; join
  initial #50 v = 1;
  initial #70 v = 2;
  initial begin #1 $callbacks; $scopes; end
endmodule
"""
# None; one; the first of two; the other after the first is removed; none again. Each is
# what vpi_handle and vpi_iterate give, and none of them is unrelated to an object.
OBJECTS = ["variable", "select", "net", "terminal", "queue", "later", "block", "statement",
           "expression"]
SCOPES = {"top": "vpiModule", "top.one": "vpiModule", "top.one.t": "vpiTask",
          "top.one.f": "vpiFunction", "top.named": "vpiNamedBegin", "top.gen": "vpiGenScope",
          "top.gen.named": "vpiNamedBegin", "top.fork_": "vpiNamedFork", "top.bus": "vpiInterface",
          "top.edges": "vpiClockingBlock", "pack::": "vpiPackage", "top.made": "vpiClassDefn",
          "top.made::go": "vpiTask"}


def expected():
    lines = ["unrelated: 1 1 of 2", "removed: 0 1 of 1"]
    lines += [f"{name}: 0/0 1/1 1/2 unrelated 0 1/1 0/0" for name in OBJECTS]
    lines += ["module: 0/0", "other: 1", "registered 1 1"]
    for name, kind in SCOPES.items():
        # The first one is removed after the first change.
        told = ["first", "second"] if name == "top" else ["second"]
        lines += [f"  {who} reason 1 {kind} {name}" for who in told]
        lines += [f"{name}: 1 with {len(told)} calls"]
    return lines + [f"{name}: 0 with 0 calls ERROR the VPI interactive scope is a named scope of "
                    "the design" for name in ("top.v", "top.row")]


if __name__ == "__main__":
    sys.exit(vpi_designs.main(__doc__, "callback_objects", {"objects": (DESIGN, expected())}))
