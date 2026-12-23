// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

`define PORT(name) input logic name
`define CELL(name) ansi name (.*);

interface link(input logic clk);
  logic ready;
  modport user(input ready);
endinterface

module ansi(input logic a, b,
            `PORT(c),
            output .q(y));
  logic y;
  assign y = a & b & c;
endmodule

module older(a, .renamed(b), .same(same), bus[1:0], {left, right}, .pair({left, right}), , up,
             .side(other));
  input a;
  input b, same;
  input [3:0] bus;
  input left;
  input
        right;
  link.user up, other;
endmodule

module bound(input logic a);
endmodule

bind ansi bound extra(.a(a));

module positions;
  logic a, b, c;
  wire q;
  link l(.clk(a));
  ansi first(.*), second(.*);
  `CELL(third)
  if (1) begin : block
    ansi row[1:0] (.a(a), .b(b), .c(c), .q());
  end
  older o(a, b, c, {a, b}, {a, b}, {a, b}, , l, l);
	/* 日本 */ ansi tabbed(.*);
endmodule
