// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// P5.4 measurement: a clocking block of eight inputs and eight outputs. Each
// cycle the driver reads every input (eight samples) and drives every
// output (eight drives); +n=<cycles> sets the number of cycles.
`timescale 1ns/1ns
module top;
  logic clk = 0;
  logic [31:0] s0 = 0, s1 = 1, s2 = 2, s3 = 3, s4 = 4, s5 = 5, s6 = 6, s7 = 7;
  logic [31:0] o0, o1, o2, o3, o4, o5, o6, o7;
  clocking cb @(posedge clk);
    input s0, s1, s2, s3, s4, s5, s6, s7;
    output o0, o1, o2, o3, o4, o5, o6, o7;
  endclocking
  int unsigned n = 1;
  logic [31:0] acc = 0;
  initial forever #5 clk = ~clk;
  // The sources change between events, as a design's would.
  always @(negedge clk) begin
    s0 <= s0 + 1; s1 <= s1 + 3; s2 <= s2 ^ o0; s3 <= s3 + o1;
    s4 <= s4 - 1; s5 <= s5 + o7; s6 <= s6 ^ 32'h5a5a; s7 <= s7 + 7;
  end
  initial begin
    void'($value$plusargs("n=%d", n));
    repeat (n) begin
      @(cb);
      acc = acc + (cb.s0 ^ cb.s1) + (cb.s2 ^ cb.s3) + (cb.s4 ^ cb.s5) + (cb.s6 ^ cb.s7);
      cb.o0 <= acc; cb.o1 <= acc + 1; cb.o2 <= acc + 2; cb.o3 <= acc + 3;
      cb.o4 <= acc + 4; cb.o5 <= acc + 5; cb.o6 <= acc + 6; cb.o7 <= acc + 7;
    end
    @(cb);
    $display("acc=%h o7=%h", acc, o7);
    $finish;
  end
endmodule
