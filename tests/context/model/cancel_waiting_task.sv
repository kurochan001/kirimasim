// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  timeunit 1ns;
  timeprecision 1ns;
  bit gate, delayed;
  logic [7:0] source = 8'b10xz_0101;
  logic [7:0] q = 8'h39;
  int iteration, entered, resumed, child_returns, survivor_returns;

  task automatic pending();
    logic [7:0] held;
    held = source;
    entered = entered + 1;
    if (delayed) #5;
    else @(posedge gate);
    resumed = resumed + 1;
    q <= held;
  endtask

  initial begin
    pending();
    survivor_returns = survivor_returns + 1;
  end

  initial begin
    for (iteration = 0; iteration < 8; ++iteration) begin
      delayed = iteration[1];
      begin : group
        fork
          begin
            pending();
            child_returns = child_returns + 1;
          end
        join_none
        #1;
        source = '1;
        if (iteration[0]) disable group;
        else disable fork;
      end
      // Cross both the event and the original delay deadline after cancellation.
      gate = 1;
      #6;
      gate = 0;
    end
    wait fork;
    #3;
    $display("%0d entered=%0d resumed=%0d child=%0d survivor=%0d q=%b",
             $time, entered, resumed, child_returns, survivor_returns, q);
  end
endmodule
