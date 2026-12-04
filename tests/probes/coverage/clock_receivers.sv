// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
class sampler;
  logic clk, take;
  logic [1:0] datum;
  covergroup counts @(posedge clk);
    option.per_instance = 1;
    value: coverpoint datum iff (take) { bins lane[] = {[0:3]}; }
  endgroup
  function new();
    clk = 0;
    take = 1;
    counts = new;
  endfunction
endclass
module top;
  sampler a, b, alias_a;
  initial begin
    a = new; b = new; alias_a = a;
    a.datum = 0; a.clk = 1; a.datum = 3; a.clk = 0;
    b.datum = 3; b.clk = 1; b.clk = 0;
    a.counts.stop(); a.clk = 1; alias_a.counts.start();
    a.datum = 1; a.clk = 1; a.clk = 0;
    alias_a.datum = 2; a.clk = 1'bz; a.datum = 1; a.clk = 1;
    b.take = 1'bx; b.clk = 1'bx; b.clk = 0;
    b.take = 1; b.clk = 1; b.clk = 0;
    $display("%0.0f %0.0f", a.counts.get_inst_coverage(), b.counts.get_inst_coverage());
  end
endmodule
