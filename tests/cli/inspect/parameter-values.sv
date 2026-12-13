// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

typedef logic [1:5] ascending_t;

module entry #(
  parameter logic signed [11:0] MIXED = 12'b00x0z0101010,
  parameter logic signed [8:0] SIGNED_VAL = -9,
  parameter logic [128:0] VERY_WIDE = 129'h100000000000000000000000000000001,
  parameter real FRACTION = 0.1,
  parameter string LABEL = "line\n\"quoted\"",
  parameter int OVERRIDE = 7,
  parameter type Word = logic [7:0]
);
  localparam int BODY = 2 * OVERRIDE;
endmodule

module parameter_top;
  entry #(.OVERRIDE(7), .Word(ascending_t)) direct();
  entry changed();
  defparam changed.OVERRIDE = 9;
endmodule
