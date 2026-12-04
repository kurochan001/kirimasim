// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Attempts per CPU second of three concurrent properties (P5.4 proposal,
// "Measurements"). +cycles=N clock events of pseudo-random stimulus; define
// one of BOOLEAN, RANGE or OPEN to add that property, or none for the run
// without assertions. The empty else keeps failures silent.
module top;
  bit clk, a, b, req, ack;
  int unsigned cycles = 1000, state = 32'h1234_5678;
`ifdef BOOLEAN
  p: assert property (@(posedge clk) a || b || !req) else ;
`elsif RANGE
  p: assert property (@(posedge clk) a ##[1:4] b) else ;
`elsif OPEN
  p: assert property (@(posedge clk) req |-> ##[1:$] ack) else ;
`endif
  initial begin
    void'($value$plusargs("cycles=%d", cycles));
    repeat (cycles) begin
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      {a, b, req, ack} = state[3:0];
      #1 clk = 1;
      #1 clk = 0;
    end
    $display("cycles=%0d state=%h", cycles, state);
  end
endmodule
