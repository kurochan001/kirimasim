// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

typedef struct packed {
  logic [2:0] tag;
  bit valid;
} payload_t;

interface channel;
  logic [3:0] data;
  modport reader(input data);
endinterface

module leaf #(parameter int WIDTH = 4, parameter type Item = logic [3:0])
             (input logic [WIDTH-1:0] in_word, output Item out_word);
  localparam int DOUBLE_WIDTH = 2 * WIDTH;
endmodule

module split_port(.view(bus[3:2]), .both({right, left}), , .out(q));
  input [3:0] bus;
  input right;
  input left;
  output q;
endmodule

module watcher(channel.reader link, input logic [1:0] values[3:1], input payload_t packed_value);
endmodule

module shell(input logic [3:0] signal_word, output logic [3:0] result);
  leaf inner(.in_word(signal_word), .out_word(result));
endmodule

module top;
  wire [3:0] source;
  wire [1:0] pair;
  wire [3:0] four;
  wire [3:0] shelf_a;
  wire [3:0] shelf_b;
  wire one;
  logic [1:0] values[3:1];
  payload_t packed_value;
  channel ch();

  split_port split(.view(pair), .both(pair), .out(one));
  watcher watch(.link(ch), .values(values), .packed_value(packed_value));
  leaf #(4, payload_t) named(.in_word(source), .out_word(four));
  leaf overridden(.in_word(pair), .out_word());
  defparam overridden.WIDTH = 2;
  leaf bank[4:2](.in_word(source), .out_word());
  leaf ascending[-1:1](.in_word(source), .out_word());
  shell shelf_first(.signal_word(source), .result(shelf_a));
  shell shelf_second(.signal_word(source), .result(shelf_b));
  for (genvar k = 1; k <= 2; k++) begin : group
    leaf inside_group(.in_word(source), .out_word());
  end
endmodule
