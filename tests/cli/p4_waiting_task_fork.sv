// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  timeunit 1ns;
  timeprecision 1ns;
  logic [7:0] source = 8'b10xz_1010;
  logic [7:0] tick_value, caller_value, active_q, q = 8'h39;
  bit fast, early_edge, late_edge, joined;
  int entered, completed;
`ifdef CAPTURE_PARENT
  bit copied_cookie;
`endif

  task automatic capture(input logic [7:0] arg, input bit early);
    logic [7:0] held;
    held = arg;
    entered = entered + 1;
    if (early) @(posedge early_edge);
    else @(posedge late_edge);
    tick_value = held;
    q <= held;
  endtask

  initial begin
`ifdef CAPTURE_PARENT
    automatic bit cookie = 1;
`endif
    repeat (2) begin
      fork
        begin
          automatic logic [7:0] retained = source;
          capture(source, fast);
`ifdef CAPTURE_PARENT
          copied_cookie = cookie;
`endif
          caller_value = retained;
          active_q = q;
          q[3:0] <= ~retained[3:0];
          completed = completed + 1;
        end
      join_none
      #1;
      fast = 1;
      source = 8'b01zx_0101;
    end
    wait fork;
    joined = 1;
  end

  initial begin
    #3;
    source = '1;
    $display("overlap %0d %0d %0d %b %b", $time, entered, completed, joined, q);
    if ($test$plusargs("overlap")) $finish;
    early_edge = 1;
    #1;
    $display("later %0d %0d %b %b %b %b %b",
             $time, completed, joined, tick_value, caller_value, active_q, q);
`ifdef CAPTURE_PARENT
    if (!copied_cookie) $fatal(1, "fork child lost its parent capture");
`endif
    if ($test$plusargs("first_return")) $finish;
    late_edge = 1;
    #1;
    $display("earlier %0d %0d %b %b %b %b %b",
             $time, completed, joined, tick_value, caller_value, active_q, q);
  end
endmodule
