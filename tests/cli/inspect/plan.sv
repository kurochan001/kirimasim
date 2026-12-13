// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

typedef logic [7:0] byte_t;

module core #(
  parameter int    WIDTH = 8,
  parameter int    BASE  = 0,
  parameter string NAME  = "x",
  parameter real   R     = 1.5,
  parameter type   T     = logic [3:0]
) (
  input  logic [BASE+WIDTH-1:BASE] din,
  input        [31:16]             a_implicit,
  output logic [3:0][7:0]          pk,
  output byte_t [3:0]              pk_td,
  input  logic [0:7]               asc,
  input                            s
);
  localparam int LP = WIDTH * 2;
endmodule

module tb;
  logic  [15:0]     bus;
  wire   [31:16]    ai;
  logic  [3:0][7:0] pk_o;
  byte_t [3:0]      pk_td_o;
  logic  [0:7]      a8;
  logic             s1;

  core #(.WIDTH(16), .BASE(16), .NAME("one"), .R(2.25), .T(logic [7:0])) u_core (
    .din(bus), .a_implicit(ai), .pk(pk_o), .pk_td(pk_td_o), .asc(a8), .s(s1));
  core u_def ();
  core u_dp ();
  defparam u_dp.WIDTH = 4;
  for (genvar g = 0; g < 2; g++) begin : gen
    core #(.BASE(g * 8)) u_g ();
  end
endmodule
