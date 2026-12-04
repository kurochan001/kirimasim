// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  timeunit 1ns;
  timeprecision 1ns;
  import "DPI-C" context task dispatch(input int seed, output int result);
  export "DPI-C" task tick;
  int visits, result;
  task automatic tick(input int seed, output int value);
    visits++;
    #2;
    value = seed + visits;
  endtask
  initial dispatch(7, result);
endmodule
