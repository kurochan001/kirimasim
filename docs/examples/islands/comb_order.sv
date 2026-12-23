// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// The number of changes of y depends on the order of the first three processes.
module comb_order;
  logic a = 0, first, second, y;
  int changes = 0;

  always @* first = a;
  always @* second = first;
  always @* y = a ^ second;
  always @(y) changes++;

  initial begin
    #1 a = 1;
    #1 a = 0;
    #1 changes = 0;
    a = 1;
    #1 $display("y=%b after %0d changes", y, changes);
    $finish;
  end
endmodule
