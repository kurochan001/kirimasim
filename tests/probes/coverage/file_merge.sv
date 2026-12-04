// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  covergroup measure with function sample(input bit a, input bit b);
    option.per_instance = 1;
    magnitude: coverpoint a {
      option.at_least = 2;
      option.weight = 3;
      bins low = {0}; bins high = {1};
    }
    lane: coverpoint b { bins lanes[] = {[0:1]}; }
    pairs: cross magnitude, lane;
  endgroup
  measure primary, extra;
  int repeats, extras;
  task automatic more(input bit sample_high);
    extra = new;
    extra.sample(sample_high, sample_high);
  endtask
  initial begin
    if (!$value$plusargs("repeats=%d", repeats)) repeats = 1;
    if (!$value$plusargs("extras=%d", extras)) extras = 0;
    if (!$test$plusargs("none")) begin
      primary = new;
      repeat (repeats) primary.sample(0, 0);
      repeat (extras) more(1);
      $display("primary=%.3f", primary.get_inst_coverage());
    end
  end
endmodule
