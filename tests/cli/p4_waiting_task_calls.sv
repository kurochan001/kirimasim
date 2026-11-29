// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  timeunit 1ns;
  timeprecision 1ns;
  logic [7:0] data = 8'b10xz1010;
  logic [7:0] result;
  int calls, unused;
  bit suspend;

`ifdef OUTPUT_ARG
  task automatic pause_once(output int copied);
    copied = 7;
`else
  task automatic pause_once();
`endif
`ifdef IMMEDIATE_FIRST
    if (suspend) #2;
    suspend = 1;
`else
    #2;
`endif
    calls = calls + 1;
  endtask

  initial begin
    automatic logic [7:0] retained = data;
`ifdef OUTPUT_ARG
    pause_once(unused);
    pause_once(unused);
`else
    pause_once();
    pause_once();
`endif
    result = retained;
  end
  initial begin
    #1;
    data = 0;
    $display("%0d %0d", $time, calls);
    #4;
    $display("%0d %0d %b %0d", $time, calls, result, unused);
  end
endmodule
