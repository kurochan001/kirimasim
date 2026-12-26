// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Parsing accepts this design, and lowering reports the slice that is passed
// by reference as unsupported.
module unsupported_slice_ref;
  int a[4] = '{1, 2, 3, 4};

  task automatic clear(ref int part[2]);
    part = '{default: 0};
  endtask

  initial begin
    clear(a[1:2]);
    $display("%p", a);
  end
endmodule
