// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// The cost of the forms of P16. +cycles=N clock cycles of pseudo-random
// stimulus; one macro adds one form, and none gives the run without it. The
// empty else keeps failures silent.
checker follows(event clk, logic a, logic b);
  p: assert property (@clk a |-> ##[1:3] b) else ;
endchecker

module top;
  bit clk, clk2, en, a, b, c, stop;
  int unsigned cycles = 1000, state = 32'h1234_5678;
  int drawn;
  clocking cb @(posedge clk);
    input a, b;
  endclocking
`ifdef FUTURE
  global clocking gclk @(posedge clk); endclocking
`endif
  property again;
    @(posedge clk) a |-> (b or (1 |=> again));
  endproperty
  sequence last(local output int n);
    (a, n = drawn) ##[1:3] b;
  endsequence
  property kept; int n; @(posedge clk) last(n) |-> n <= drawn; endproperty

`ifdef POSEDGE
  p: assert property (@(posedge clk) a |-> ##[1:3] b) else ;
`elsif NEGEDGE
  p: assert property (@(negedge clk) a |-> ##[1:3] b) else ;
`elsif IFF
  p: assert property (@(posedge clk iff en) a |-> ##[1:3] b) else ;
`elsif CHANGE
  p: assert property (@(clk) a |-> ##[1:3] b) else ;
`elsif CLOCKING
  p: assert property (@cb cb.a |-> ##[1:3] cb.b) else ;
`elsif PAST
  p: assert property (@(posedge clk) $past(a) |-> ##[1:3] b) else ;
`elsif PAST_GATED
  p: assert property (@(posedge clk) $past(a, 1, en) |-> ##[1:3] b) else ;
`elsif IN_ALWAYS
  always @(posedge clk) p: assert property (a |-> ##[1:3] b) else ;
`elsif IN_CHECKER
  follows k(posedge clk, a, b);
`elsif TWO_CLOCKS
  p: assert property (@(posedge clk) a |-> @(posedge clk2) ##[1:3] b) else ;
`elsif FUTURE
  p: assert property (@(posedge clk) a |-> ##[1:3] $future_gclk(b)) else ;
`elsif SYNC_ABORT
  p: assert property (@(posedge clk) sync_accept_on (stop) a |-> ##[1:3] b) else ;
`elsif ASYNC_ABORT
  p: assert property (@(posedge clk) accept_on (stop) a |-> ##[1:3] b) else ;
`elsif RECURSIVE
  p: assert property (again) else ;
`elsif UNBOUNDED
  p: assert property (@(posedge clk) a |-> (b or (1 |=> s_eventually b))) else ;
`elsif OUTPUT_ARGUMENT
  p: assert property (kept) else ;
`elsif RANDCASE
  always @(posedge clk) randcase 1: drawn += 1; 2: drawn += 2; 3: drawn += 3; endcase
`elsif RANDSEQUENCE
  always @(posedge clk)
    randsequence (main)
      main : one := 1 | two := 2 | three := 3;
      one : { drawn += 1; };
      two : { drawn += 2; };
      three : { drawn += 3; };
    endsequence
`endif

  initial begin
    void'($value$plusargs("cycles=%d", cycles));
    repeat (cycles) begin
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      {a, b, c, en} = state[3:0];
      stop = state[8:5] == 0;
      #1 clk = 1;
      #1 clk2 = 1;
      #1 clk = 0;
      #1 clk2 = 0;
    end
    $display("cycles=%0d state=%h", cycles, state);
  end
endmodule
