// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Concurrent assertions: five masters of a small bus with a request, a grant,
// a ready and a response, ten properties on each. +cycles=<n> sets the length.
`timescale 1ns/1ns

module master #(parameter int ID = 0) (
    input logic clk, rst_n,
    output logic req, output logic [15:0] addr, output logic [7:0] tag,
    output logic gnt, output logic ready, output logic resp, output logic [7:0] resp_tag);
  logic [31:0] state = 32'h6C078965 * (ID + 1);
  logic [3:0] left = 0;
  enum logic [1:0] {IDLE, ASK, GRANTED, ANSWER} st = IDLE;
  always_ff @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
      st <= IDLE;
      {req, gnt, ready, resp, addr, tag, resp_tag, left} <= '0;
    end else begin
      state <= {state[30:0], state[31] ^ state[21] ^ state[1] ^ state[0]};
      gnt <= 0;
      resp <= 0;
      ready <= state[3:0] != 0;
      case (st)
        IDLE: if (state[2:0] == 0) begin
          req <= 1;
          addr <= {state[15:2], 2'b00};
          tag <= tag + 1;
          left <= state[7:4] % 6;
          st <= ASK;
        end
        ASK: if (left == 0) begin
          gnt <= 1;
          st <= GRANTED;
        end else left <= left - 1;
        GRANTED: begin
          req <= 0;
          left <= state[11:8] % 8;
          st <= ANSWER;
        end
        default: if (left == 0) begin
          resp <= 1;
          resp_tag <= tag;
          st <= IDLE;
        end else left <= left - 1;
      endcase
    end
  end
endmodule

module checks (input logic clk, rst_n, req, input logic [15:0] addr, input logic [7:0] tag,
               input logic gnt, ready, resp, input logic [7:0] resp_tag,
               output int unsigned failures, output int unsigned covered);
  default clocking @(posedge clk); endclocking
  default disable iff (!rst_n);
  initial {failures, covered} = '0;
  sequence answered(t);
    ##[1:12] resp && resp_tag == t;
  endsequence
  property held(signal);
    req && !gnt |=> $stable(signal);
  endproperty
  property response;
    logic [7:0] t;
    (gnt, t = tag) |-> answered(t);
  endproperty
  a_known: assert property (!$isunknown({req, gnt, ready, resp})) else ++failures;
  a_addr: assert property (held(addr)) else ++failures;
  a_tag: assert property (held(tag)) else ++failures;
  a_req: assert property (req && !gnt |=> req) else ++failures;
  a_grant: assert property ($rose(req) |-> ##[1:8] gnt) else ++failures;
  a_once: assert property (gnt |=> !gnt) else ++failures;
  a_need: assert property (gnt |-> req) else ++failures;
  a_response: assert property (response) else ++failures;
  a_order: assert property (gnt |=> !gnt throughout resp[->1]) else ++failures;
  a_align: assert property (req |-> addr[1:0] == 0) else ++failures;
  c_fast: cover property ($rose(req) ##1 gnt ##[1:2] resp) ++covered;
endmodule

module top;
  logic clk = 0, rst_n = 0;
  int unsigned cycles = 1000;
  int unsigned failures[5], covered[5];
  for (genvar m = 0; m < 5; ++m) begin : masters
    logic req, gnt, ready, resp;
    logic [15:0] addr;
    logic [7:0] tag, resp_tag;
    master #(.ID(m)) dut (.*);
    checks watch (.*, .failures(failures[m]), .covered(covered[m]));
  end
  initial begin
    void'($value$plusargs("cycles=%d", cycles));
    #12 rst_n = 1;
    repeat (cycles) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("failures %0d, covered %0d", failures.sum(), covered.sum());
    $finish(0);
  end
endmodule
