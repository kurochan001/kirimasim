// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  logic drive, datum;
  tri clk;
  assign (strong1, strong0) clk = drive;
  covergroup measured @(posedge clk);
    option.per_instance = 1;
    sample_bit: coverpoint datum { bins value[] = {0,1}; }
  endgroup
  measured g;
  initial begin
    drive = 0;
    #1;
    g = new;
    datum = 0; drive <= 1;
    #1;
    drive = 0;
    #1;
    datum = 1; force clk = 1; datum = 0; release clk;
    #1;
    $display("%0.0f", g.get_inst_coverage());
  end
endmodule
