// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  logic [3:0] x, mid, right, finish_value;
  logic clk;
  bit control_clock, good = 1;
  int passed;
  always_comb mid = x ^ 4'b1010;
  always_comb clk = mid[0];
  always_comb right = clk ? mid : 4'b0011;
  always_comb finish_value = right ^ mid;
`ifdef OBSERVE_INTERMEDIATE
  check_bit: assert property (@(posedge clk) good) passed++;
`elsif OBSERVE_SAMPLE
  check_bit: assert property (@(posedge control_clock) !$isunknown(mid)) passed++;
`elsif OBSERVE_DISABLE
  check_bit: assert property (@(posedge control_clock) disable iff ($isunknown(mid)) good) passed++;
`else
  check_bit: assert property (@(posedge control_clock) good) passed++;
`endif
  initial begin
    x = 0;
    #1;
    for (int i = 1; i <= 6; i++) begin
      x = i; control_clock = i[0];
      #1;
      $display("%h", finish_value);
    end
    $display("passes=%0d", passed);
  end
endmodule
