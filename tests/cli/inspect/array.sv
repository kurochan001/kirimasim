// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

interface channel;
  logic c;
  modport reader(input c);
endinterface

module ports(input wire [1:0] x, input var logic signed [-1:-2] y [2:3], output logic o,
             input logic q = 1);
endmodule

module reader(channel.reader sink [3:2]);
endmodule

module item(input wire [1:0] d);
endmodule

program client(input a);
endprogram

module top;
  wire [1:0] x;
  logic signed [-1:-2] y[2:3];
  logic o, a;
  ports u(.q(), .*);
  channel links [0:1]();
  reader s(links);
  client p(.a);
  item bank [-1:0][3:2](x);
endmodule
