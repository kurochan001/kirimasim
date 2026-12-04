// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  bit clk;
  bit [1:0] key;
  bit lane;
  covergroup cg @(posedge clk);
    k: coverpoint key { bins bucket[] = {[0:3]}; }
    t: coverpoint key { bins up = (0 => 1 => 2); bins twice = (3 [* 2]); bins any[] = ([0:3] => [0:3]); }
    b: coverpoint lane { bins flag[] = {[0:1]}; }
    pairs: cross k, b;
  endgroup
  cg group_i;
  int n;
  bit enabled;
  int unsigned word;
  initial begin
    if (!$value$plusargs("n=%d", n)) $fatal(1, "expected +n");
    enabled = $test$plusargs("collect");
    if (enabled) group_i = new;
    word = 1;
    repeat (n) begin
      word = word * 1664525 + 1013904223;
      key = word[17:16];
      lane = word[22];
      #1 clk = 1;
      #1 clk = 0;
    end
    $display("word %h", word);
  end
endmodule
