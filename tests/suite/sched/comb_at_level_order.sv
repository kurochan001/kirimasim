/*
:name: comb_at_level_order
:description: An always @* between continuous assignments is evaluated once for each change of its inputs, however many of them change
:tags: scheduling always_star islands
:type: simulation
:lrm: 1800-2023 4.7 9.2.2.2.2 9.4.2.2
:oracle: spec iverilog@13.0 verilator@5.054
:spec_check: ai
:fourstate: no
:nondeterministic: no
:expected_stdout: 1101 0110 0011
*/
// The order of the processes that one change wakes is free (4.7), so the
// settled values are what the standard decides. The counts of this file
// (tests/perf_counts) hold the number of evaluations: the 5 members once per
// change of in, and the 4 continuous assignments once at time 0.
module top;
  logic [3:0] in, y;
  wire [3:0] a = in + 4'd1;
  wire [3:0] b = a ^ 4'd6;
  wire [3:0] c = b + a;
  always @* y = in ^ a ^ b ^ c;
  wire [3:0] out = y + 4'd1;
  initial begin
    in = 4'd2;
    #1 $write("%b", out);
    in = 4'd5;
    #1 $write(" %b", out);
    in = 4'd12;
    #1 $display(" %b", out);
  end
endmodule
