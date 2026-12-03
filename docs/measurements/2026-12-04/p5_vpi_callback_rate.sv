// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
    timeunit 1ns;
    timeprecision 1ns;
    bit clk;
    int n, mode;
    initial begin
        if (!$value$plusargs("n=%d", n)) n = 16;
        if (!$value$plusargs("mode=%d", mode)) mode = 0;
        $p5_cb_begin(n, mode);
        if (mode == 1)
            repeat(n) begin #1; clk = !clk; end
        else
            #(n);
        #1;
        $p5_cb_finish;
        $finish;
    end
endmodule
