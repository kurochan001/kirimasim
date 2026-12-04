/*
:name: sva_operator_prop_not_s_until_with_vneg_assert_disable_sampled
:description: assert property of one operator on one operand shape against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.9 16.12 16.14 F.5
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_operator_matrix.py@1
:top_module: top
:expected_stdout: @sva_operator_prop_not_s_until_with_vneg_assert_disable_sampled.expected
*/
module top;
  bit clk, a, b, c, d, r;
  int t;
  assert property (@(posedge clk) disable iff ($sampled(r)) not ((not ((a |-> (b ##1 a)) and nexttime (b |-> a))) s_until_with (not ((c |-> (d ##1 c)) and nexttime (d |-> c))))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [4:0] trace [32] = '{5'b00110, 5'b11010, 5'b10010, 5'b00010, 5'b01010, 5'b01010, 5'b01110, 5'b00000, 5'b11000, 5'b11100, 5'b01010, 5'b11010, 5'b00010, 5'b01101, 5'b00110, 5'b11110, 5'b10100, 5'b00111, 5'b11010, 5'b11110, 5'b01010, 5'b01000, 5'b01000, 5'b00111, 5'b10100, 5'b00110, 5'b11000, 5'b01010, 5'b11010, 5'b01010, 5'b01100, 5'b11110};
    foreach (trace[i]) begin
      {a, b, c, d, r} = trace[i];
      #5 clk = 1; t = i;
      #5 clk = 0;
    end
  end
endmodule
