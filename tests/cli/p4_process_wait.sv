// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Ordinary initial and always bodies that wait for a fixed delay or a single
// slot event and go on after it. Each candidate appends a 4-bit tag to order
// when it runs, so the trace shows the wake order. Locals that live across a
// wait carry X/Z. Overlapping NBAs from one process and from two processes in
// one time slot show the issue order. A #0 wait goes on in the Inactive region.
module top;
  timeunit 1ns;
  timeprecision 1ns;
  logic [7:0] src = 8'b10xz_1010;
  logic [7:0] q = 8'h39;
  logic [7:0] diff;
  logic [63:0] order;
  bit clk;

  // Fixed delay inside a loop; held and i live in the frame across each wait.
  initial begin : delay_loop
    automatic logic [7:0] held = src;
    for (int i = 0; i < 3; i++) begin
      #2;
      q <= held;
      q[3:0] <= 4'(i);
      order = {order[59:0], 4'h1};
    end
  end

  // An always body with a fixed delay: clk rises at 2, 6, 10, 14.
  always #2 clk = ~clk;

  // A slot edge inside a counted loop of an initial body.
  initial begin : edge_loop
    repeat (2) @(posedge clk) begin
      order = {order[59:0], 4'h2};
      q[7:4] <= 4'b0z1x;
    end
  end

  // An always body that starts with a slot edge and then waits for #0.
  always @(posedge clk) begin
    order = {order[59:0], 4'h3};
    #0 order = {order[59:0], 4'h4};
  end

  // Any change of a vector slot; prior lives in the frame across the wait.
  initial begin : change_wait
    automatic logic [7:0] prior = src;
    @(src);
    diff = prior ^ src;
    order = {order[59:0], 4'h5};
  end

  initial begin : observer
    #1;
    src = 8'hff;
    $display("t=%0t order=%h q=%b", $time, order, q);
    if ($test$plusargs("prefix")) $finish;
    #2;
    $display("t=%0t order=%h q=%b", $time, order, q);
    #4;
    $display("t=%0t order=%h q=%b", $time, order, q);
    #10;
    $display("t=%0t order=%h q=%b diff=%b clk=%b", $time, order, q, diff, clk);
    $finish;
  end
endmodule
