// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// A flip-flop with an asynchronous reset, for the exit test of embedding M1.
module counter(input logic clk, input logic rst, input logic [7:0] step,
               output logic [7:0] count, output logic odd);
  always_ff @(posedge clk or posedge rst)
    if (rst) count <= 0; else count <= count + step;
  assign odd = count[0];
endmodule
