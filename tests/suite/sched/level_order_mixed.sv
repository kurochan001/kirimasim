/*
:name: level_order_mixed
:description: Members of one level of an island, one of them with a loop, are evaluated once for each change of their inputs
:tags: scheduling always_comb islands
:type: simulation
:lrm: 1800-2023 4.7 9.2.2.2 10.3.2
:oracle: spec iverilog@13.0 verilator@5.054
:spec_check: ai
:fourstate: no
:nondeterministic: no
:expected_stdout: 1101 1000 1011 1010
*/
// The order of the processes that one change wakes is free (4.7), so the
// settled values are what the standard decides. The counts of this file
// (tests/perf_counts) hold the number of evaluations: the 5 members once per
// change of in, and the 3 always_comb once at time 0.
module top;
  logic [3:0] in, low, ones, mid;
  wire [3:0] high = in ^ 4'd6;
  always_comb begin
    ones = 0;
    for (int i = 0; i < 4; i++) ones = ones + {3'd0, in[i]};
  end
  always_comb begin
    low[1:0] = in[3:2];
    low[3:2] = in[1:0];
  end
  always_comb if (ones[0]) mid = low + high; else mid = low ^ high;
  wire [3:0] out = mid + ones;
  initial begin
    in = 4'd2;
    #1 $write("%b", out);
    in = 4'd5;
    #1 $write(" %b", out);
    in = 4'd12;
    #1 $write(" %b", out);
    in = 4'd15;
    #1 $display(" %b", out);
  end
endmodule
