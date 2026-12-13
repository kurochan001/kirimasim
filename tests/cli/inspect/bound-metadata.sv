// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

`timescale 10ns/1ps

module tap_leaf(input logic [4:4] data);
endmodule

module tap_parent(input logic [4:4] data);
  tap_leaf inner(.data(data));
endmodule

module tapped(input logic scalar_signal, input logic [4:4] one_bit_vector);
  mailbox unsupported_during_simulation;
endmodule

bind tapped tap_parent injected(.data(one_bit_vector));

module metadata_top;
  logic signal_value;
  tapped target(.scalar_signal(signal_value), .one_bit_vector({signal_value}));
endmodule
