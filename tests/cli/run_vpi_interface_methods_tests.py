#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The declarations in an interface of the tasks and functions that modules define, in VPI (IEEE
1800-2023 37.8): the kind of each, every definition of it, and the routine that a call names."""
import sys

import vpi_designs

TEXT = """interface bus;
  extern function int get(int from);
  extern forkjoin task tick();
  extern forkjoin task none();
  modport out(export task put(input int what, input int there));
  task own(); endtask
endinterface
interface quiet; task own(); endtask endinterface
module bank(bus b); task b.tick(); endtask endmodule
module maker(bus.out b); task b.put(input int what, input int there); endtask endmodule
module owner(bus b); function int b.get(int from); return from; endfunction endmodule
module top; bus i(); quiet q(); bank x(i); owner o(i); maker m(i); bank y(i);
  initial begin
    i.tick(); i.put(1, 2); void'(i.get(3)); y.b.tick(); i.own();
    $methods("top.i", "top.q");
  end
endmodule
"""
LINES = """top.i: declares
 vpiInterfaceTfDecl vpiExternAcc, line 5, instance 1, parent 1
  task top.m.b.put (what) (there), first 1, instance top.m
 vpiInterfaceTfDecl vpiExternAcc, line 2, instance 1, parent 1
  function top.o.b.get (from), first 1, instance top.o
 vpiInterfaceTfDecl vpiForkJoinAcc, line 3, instance 1, parent 1
  task top.x.b.tick, first 1, instance top.x
  task top.y.b.tick, first 0, instance top.y
 vpiInterfaceTfDecl vpiForkJoinAcc, line 4, instance 1, parent 1
top.q: declares none
vpiTaskCall of no one routine
vpiTaskCall of top.m.b.put
vpiFuncCall of top.o.b.get
vpiTaskCall of top.y.b.tick
vpiTaskCall of top.i.own"""

if __name__ == "__main__":
    sys.exit(vpi_designs.main(__doc__.splitlines()[0], "interface_methods",
                              {"declarations": (TEXT, LINES.splitlines())}))
