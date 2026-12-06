// The testbench of the P6 M8 acceptance: the netlist (acc_net) and the RTL
// (acc) side by side on the same inputs, from a xorshift generator, changed
// at the falling edge; their outputs are compared at each falling edge, and
// a checksum of the netlist's outputs is printed at the end, with the
// number of comparisons that differ and the first of them (-1: none).
//
// SDF: the netlist is annotated from acc.sdf in the working directory.
// VIOLATE=<cycle>, VIOLATE_FF=<instance>, LEAD=<ns>: the violation on
// purpose. The data input of that flip-flop of the netlist takes the
// other value LEAD ns before the clock edge of that cycle, inside its
// setup window, and is released 2 ns after the edge.
`timescale 1ns/1ps
`ifndef CYCLES
`define CYCLES 20000
`endif
module tb;
  reg clk = 0, rst_n = 0, load = 0, go = 0, push = 0, pop = 0;
  reg [7:0] din = 0;
  wire [7:0] sum_n, sum_r, dout_n, dout_r;
  wire [15:0] lfsr_n, lfsr_r;
  wire [11:0] prod_n, prod_r;
  wire [1:0] state_n, state_r;
  wire done_n, done_r, full_n, full_r, empty_n, empty_r;
  acc_net n(.clk(clk), .rst_n(rst_n), .din(din), .load(load), .go(go), .push(push), .pop(pop),
            .sum(sum_n), .lfsr(lfsr_n), .state(state_n), .done(done_n), .prod(prod_n),
            .dout(dout_n), .full(full_n), .empty(empty_n));
  acc r(.clk(clk), .rst_n(rst_n), .din(din), .load(load), .go(go), .push(push), .pop(pop),
        .sum(sum_r), .lfsr(lfsr_r), .state(state_r), .done(done_r), .prod(prod_r),
        .dout(dout_r), .full(full_r), .empty(empty_r));
  wire [64:0] out_n = {sum_n, lfsr_n, state_n, done_n, prod_n, dout_n, full_n, empty_n};
  wire [64:0] out_r = {sum_r, lfsr_r, state_r, done_r, prod_r, dout_r, full_r, empty_r};
  always #5 clk = ~clk;
  integer i, bad = 0, first = -1;
  reg [31:0] s = 32'h1357_9bdf;
  reg [64:0] check = 0;
`ifdef SDF
  initial $sdf_annotate("acc.sdf", n);
`endif
`ifdef VIOLATE
  reg was;
  initial begin
    // The rising edges of the clock are at 10k + 5 ns.
    #(10 * `VIOLATE + 5 - `LEAD);
    was = n.`VIOLATE_FF.D;
    force n.`VIOLATE_FF.D = ~was;
    #(`LEAD + 2) release n.`VIOLATE_FF.D;
  end
`endif
  initial begin
    #12 rst_n = 1;
    for (i = 0; i < `CYCLES; i = i + 1) begin
      @(negedge clk);
      if (out_n !== out_r) begin
        if (bad == 0) first = i;
        bad = bad + 1;
      end
      check = {check[63:0], check[64]} ^ out_n;
      s = s ^ (s << 13);
      s = s ^ (s >> 17);
      s = s ^ (s << 5);
      din = s[7:0];
      load = s[8] & s[9];
      go = s[10];
      push = s[11];
      pop = s[12] & s[13];
    end
    $display("cycles=%0d mismatches=%0d first=%0d checksum=%h", `CYCLES, bad, first, check);
    $finish;
  end
endmodule
