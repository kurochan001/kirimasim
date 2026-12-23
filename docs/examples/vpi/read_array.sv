// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  int bank[2:1][0:2] = '{'{20, 21, 22}, '{10, 11, 12}};
  initial begin
    $read_bank;
    $display("bank[1][0] is now %0d", bank[1][0]);
    $finish;
  end
endmodule
