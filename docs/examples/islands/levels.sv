// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Four combinational processes in three dependency levels.
module levels;
  logic [31:0] a = 1, b = 2;
  logic [31:0] sum, mix, pick;
  wire parity;

  always_comb sum = a + b;
  always @* mix = a ^ b;
  always_comb pick = sum > mix ? sum : mix;
  assign parity = ^pick;

  initial begin
    repeat (1000) begin
      #1 a = a * 5 + 1;
      b = b + a;
    end
    #1 $display("pick=%h parity=%b", pick, parity);
    $finish;
  end
endmodule
