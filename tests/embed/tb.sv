// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// The direct run that exit_host.c repeats through the libraries: the same
// inputs at the same times, and the outputs one tick later.
module tb;
  logic clk, rst;
  logic [7:0] s1, s2, q1, q2;
  logic o1, o2;
  logic [64:0] a, sum;
  logic [31:0] b;
  logic [127:0] q;
  int unsigned x = 1, w0, w1, w2;
  counter c1(clk, rst, s1, q1, o1);
  counter c2(clk, rst, s2, q2, o2);
  mix m1(clk, a, b, sum, q);
  function automatic int unsigned next();
    x = x * 1103515245 + 12345;
    return x;
  endfunction
  initial begin
    for (int k = 0; k < 40; k++) begin
      clk = k % 2;
      rst = k < 2;
      s1 = next();
      s2 = next();
      w0 = next();
      w1 = next();
      w2 = next();
      a = {w2[0], w1, w0};
      b = next();
      if (k % 7 == 3) a[5] = 1'bx;
      if (k % 11 == 5) b[31:28] = 4'bzzzz;
      #1 $display("k=%0d q1=%b o1=%b q2=%b o2=%b sum=%b q=%b", k, q1, o1, q2, o2, sum, q);
      #9;
    end
    $finish;
  end
endmodule
