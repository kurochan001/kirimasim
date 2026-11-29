// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  timeunit 1ns;
  timeprecision 1ns;
  logic [7:0] source = 8'b10xz_1010;
  logic [7:0] q = 8'h39;
  logic [7:0] before_wait, after_wait, at_return;
  bit entered, returned, clk;

  task automatic capture(input logic [7:0] arg);
    logic [7:0] held;
    held = arg;
    before_wait = held;
`ifdef EDGE_WAIT
    @(posedge clk);
`else
    #3;
`endif
    after_wait = held;
    q <= held;
  endtask

  initial begin : caller
    entered = 1;
    capture(source);
    at_return = q;
    q[3:0] <= 4'b0101;
    returned = 1;
  end

  initial begin : observer
    #1;
    source = 8'hff;
    $display("suspended t=%0d entered=%b returned=%b saved=%b q=%b",
             $time, entered, returned, before_wait, q);
    if ($test$plusargs("prefix")) $finish;
    @(posedge returned);
    $display("returned t=%0d saved=%b source=%b old=%b active=%b",
             $time, after_wait, source, at_return, q);
    #1;
    $display("committed t=%0d q=%b", $time, q);
    $finish;
  end

`ifdef EDGE_WAIT
  initial #5 clk = 1;
`endif
endmodule
