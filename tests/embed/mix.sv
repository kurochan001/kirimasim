// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Ports of several words, a combinational output and a registered one, for
// the exit test of embedding M1.
module mix(input logic clk, input logic [64:0] a, input logic [31:0] b,
           output logic [64:0] sum, output logic [127:0] q);
  assign sum = a + b;
  always_ff @(posedge clk) q <= {a[63:0], b, ~b};
endmodule
