// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// A constant delay that a generated body registers at 10 ns takes the time
// past the largest time: the run reports the VM's design error at that wait.
module top;
  timeunit 1ns;
  timeprecision 1ns;
  int x;
  initial begin
    #10;
    x = 1;
    #(64'hffff_ffff_ffff_fffa);
    x = 2;
  end
endmodule
