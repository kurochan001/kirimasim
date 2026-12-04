// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  logic [3:0] x, mid, right, finish_value;
  logic clk;
  always_comb mid = x ^ 4'b1010;
  always_comb clk = mid[0];
  always_comb right = clk ? mid : 4'b0011;
  always_comb finish_value = right ^ mid;
  covergroup observed @(posedge clk);
    option.per_instance = 1;
    input_value: coverpoint mid { bins all_values[] = {[0:15]}; }
  endgroup
  observed g;
  initial begin
    x = 0;
    #1;
    for (int i = 1; i <= 6; i++) begin
      x = i;
      #1;
      if (i == 2 && $test$plusargs("observe")) g = new;
      $display("%h", finish_value);
    end
  end
endmodule
