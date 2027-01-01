// Copyright (c) 2027 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Each pair must release both admissions before the next pair starts.
// A killed waiter must never see the event of a later pair (9.6.3).
module top;
  event ready;
  int total, stale, dirty;
  task automatic receive(input int tag);
    logic [15:0] saved;
    if (saved !== 'x) dirty++;
    saved = tag;
    @ready total += saved;
  endtask
  initial begin
    for (int i = 1; i <= 64; ++i) begin
      fork
        receive(i);
        #1 ->ready;
      join
      fork
        @ready stale++;
        #1;
      join_any
      disable fork;
    end
    ->ready;
    #1 $display("%0d %0d %0d", total, stale, dirty);
  end
endmodule
