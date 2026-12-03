// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// IEEE 1800-2023 4.9.6, 24.3.2 and 24.4; kirimasim #160.
`timescale 1ns/1ps
typedef struct { logic [3:0] word; logic valid; } sample_t;

program observer(input logic [3:0] data, input var sample_t sample,
                 input logic [1:0] mask);
  initial begin
    repeat (2) begin
      #1;
      if (data !== $root.top.data || sample.word !== $root.top.data ||
          sample.valid !== $root.top.data[0] || mask !== ~$root.top.data[1:0])
        $fatal(1, "program inputs differ from the driving design after its NBA");
    end
    #1 $display("aggregate and expression inputs settled");
  end
endprogram

program sliced(.middle(bits[2:1]));
  input [3:0] bits;
  initial begin
    repeat (2) begin
      #1;
      if (bits[2:1] !== $root.top.data[3:2])
        $fatal(1, "selected program input differs from the driving design after its NBA");
    end
    #1 $display("selected inputs settled");
  end
endprogram

module top;
  logic [3:0] data = 0;
  sample_t sample;
  always_comb begin
    sample.word = data;
    sample.valid = data[0];
  end
  observer u(data, sample, ~data[1:0]);
  sliced s(data[3:2]);
  initial begin
    #1 data <= 4'h9;
    #1 data <= 4'h6;
  end
endmodule
