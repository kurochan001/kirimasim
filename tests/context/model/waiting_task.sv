// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
  timeunit 1ns;
  timeprecision 1ns;
  bit completed;
  task automatic pause_once();
    #3;
    completed = 1;
  endtask
  initial pause_once();
endmodule
