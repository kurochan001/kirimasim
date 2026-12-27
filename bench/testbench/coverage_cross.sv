// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Functional coverage: four units each send a request on every clock, and a
// covergroup per unit samples it, with bins of values, ranges and
// transitions, illegal and ignored values, and two crosses. +cycles=<n> sets
// the length.
`timescale 1ns/1ns

package request_pkg;
  typedef enum logic [2:0] {IDLE, READ, WRITE, SWAP, FLUSH, LOCK} op_t;
  typedef struct packed {
    op_t         op;
    logic [1:0]  size;
    logic [2:0]  burst;
    logic [15:0] addr;
    logic        error;
  } request_t;
endpackage

module unit #(parameter int ID = 0) (input logic clk, output request_pkg::request_t req);
  import request_pkg::*;
  logic [31:0] state = 32'h1D872B41 + ID * 32'h9E3779B9;
  function automatic logic [31:0] next(logic [31:0] s);
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  endfunction
  always_ff @(posedge clk) begin
    state     <= next(state);
    req.op    <= op_t'(state[2:0] % 6);
    req.size  <= state[4:3];
    req.burst <= state[7:5];
    req.addr  <= state[23:8];
    req.error <= state[31:27] == 0;
  end
endmodule

covergroup request_cg (string name, int unsigned limit) with function sample (
    request_pkg::request_t r, bit accepted);
  option.per_instance = 1;
  option.name = name;
  op: coverpoint r.op {
    bins idle = {request_pkg::IDLE};
    bins move[] = {request_pkg::READ, request_pkg::WRITE, request_pkg::SWAP};
    bins control = {request_pkg::FLUSH, request_pkg::LOCK};
    bins back_to_back = (request_pkg::WRITE => request_pkg::READ);
  }
  size: coverpoint r.size;
  burst: coverpoint r.burst iff (r.op != request_pkg::IDLE) {
    bins single = {0};
    bins short_burst[] = {[1:3]};
    bins long_burst = {[4:6]};
    ignore_bins reserved = {7};
  }
  addr: coverpoint r.addr {
    bins low = {[0:255]};
    bins page[8] = {[256:limit]};
    bins high = default;
  }
  error: coverpoint r.error iff (accepted);
  op_size: cross op, size;
  op_burst_error: cross op, burst, error {
    ignore_bins quiet = binsof(op.idle);
  }
endgroup

module top;
  import request_pkg::*;
  logic clk = 0;
  int unsigned cycles = 1000;
  request_t req [4];
  for (genvar u = 0; u < 4; ++u) begin : units
    unit #(.ID(u)) one (.clk, .req(req[u]));
    request_cg cg = new($sformatf("unit%0d", u), 16'hEFFF);
    bit accepted = 0;
    always @(posedge clk) begin
      accepted <= !accepted || req[u].size == 0;
      cg.sample(req[u], accepted);
    end
  end
  function automatic void show(string name, request_cg cg);
    $display("%s %0.4f op %0.4f op_size %0.4f op_burst_error %0.4f", name, cg.get_inst_coverage(),
             cg.op.get_inst_coverage(), cg.op_size.get_inst_coverage(),
             cg.op_burst_error.get_inst_coverage());
  endfunction
  initial begin
    void'($value$plusargs("cycles=%d", cycles));
    repeat (cycles) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    show("unit0", units[0].cg);
    show("unit1", units[1].cg);
    show("unit2", units[2].cg);
    show("unit3", units[3].cg);
    $finish(0);
  end
endmodule
