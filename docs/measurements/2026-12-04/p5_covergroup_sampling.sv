// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  covergroup cg with function sample(input bit [1:0] key, input bit lane);
    option.per_instance = 1;
    k: coverpoint key { bins bucket[] = {[0:3]}; }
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
      if (enabled) group_i.sample(word[17:16], word[22]);
    end
    $display("word %08x", word);
  end
endmodule
