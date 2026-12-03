// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
class sample;
  rand bit [2:0] exact;
  rand bit [31:0] wide;
  rand bit [1:0] flag;
  constraint c {
    exact dist { [0:2] :/ 3, [3:6] := 2 };
    wide inside {[31:67]};
    solve flag before wide;
    (flag == 3) -> wide < 40;
  }
endclass
module top;
  sample item;
  initial begin
    item = new;
    repeat (80) begin
      if (!item.randomize()) $fatal;
      $display("%0d %0d %0d", item.exact, item.flag, item.wide);
    end
  end
endmodule
