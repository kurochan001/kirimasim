// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Controls for generated bodies that enter their own waits. Each control
// differs from a generated body only in its wait, which the first slice
// leaves to the VM: a named event, an iff guard, two items, a variable
// delay, a level wait and a cycle without a wait. A delay with X bits, which
// front turns into zero steps, is generated. Two fork branches that wait in
// generated code are cancelled by disable fork while they wait. A program
// initial that waits in generated code ends the run when it ends. Stimulus
// changes at even times; the observer prints at odd times, so each marker
// shows when its process woke.
module top;
  timeunit 1ns;
  timeprecision 1ns;
  event ev;
  bit clk, en, a, b;
  int d = 4;
  logic [7:0] w = 8'h0f;
  int hits[12];

  initial begin : named_event
    @ev;
    hits[0] = 1;
  end

  initial begin : guarded_edge
    @(posedge clk iff en);
    hits[1] = 2;
  end

  initial begin : two_items
    @(a or b);
    hits[2] = 3;
  end

  initial begin : variable_delay
    #(d);
    hits[3] = 4;
  end

  initial begin : level_wait
    wait (w == 8'hf0);
    hits[4] = 5;
  end

  initial begin : cycle_without_wait
    for (int i = 0; i < 4; i++)
      if (i[0]) #1;
    hits[5] = 6;
  end

  initial begin : unknown_delay
    #(1'bx);
    hits[6] = 7;
  end

  initial begin : parent
    fork
      begin
        #5;
        hits[7] = 8;
      end
      begin
        @(posedge clk);
        hits[8] = 9;
      end
    join_none
    #1 disable fork;
    hits[9] = 10;
  end

  initial begin : stimulus
    #2 clk = 1;
    #2 clk = 0;
    en = 1;
    #2 clk = 1;
    ->ev;
    a = 1;
    w = 8'hf0;
  end

  initial begin : observer
    for (int t = 1; t < 9; t += 2) begin
      #1;
      foreach (hits[i]) $write("%0d ", hits[i]);
      $display("t=%0t", $time);
      #1;
    end
    #6;
    foreach (hits[i]) $write("%0d ", hits[i]);
    $display("t=%0t", $time);
  end
endmodule

program ending;
  timeunit 1ns;
  timeprecision 1ns;
  initial begin
    #4;
    top.hits[10] = 11;
    #12;
    top.hits[11] = 12;
  end
endprogram
