// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Bits of trireg nets that ports join to other nets keep nodes of their own,
// and one that nothing writes starts as x at the size of its net (6.7.1,
// SIR_SPEC.md 3.5).
module pair(inout wire [1:0] p);
endmodule
module top;
  trireg (small) [1:0] low;
  trireg (large) [1:0] high;
  pair joined({low[0], high[1]});
  initial #1 $display("%v %v", low[0], high[1]);
endmodule
