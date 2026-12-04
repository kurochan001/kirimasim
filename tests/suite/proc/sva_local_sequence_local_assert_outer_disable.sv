/*
:name: sva_local_sequence_local_assert_outer_disable
:description: assert property with assertion local variables, match item calls or sequence methods against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.11 16.13.6 F.4.3 F.5.4 F.5.5
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_local_matrix.py@1
:top_module: top
:expected_stdout: @sva_local_sequence_local_assert_outer_disable.expected
*/
module top;
  bit clk, a, b, c, d, r;
  bit [1:0] v;
  int t;
  function automatic void note(int k, int x, int y);
    $display("%0d note %0d %0d %0d", t, k, x, y);
  endfunction
  sequence s_y;
    bit [1:0] y;
    (b, y = v) ##1 (v == y);
  endsequence
  property p;
    a |-> s_y;
  endproperty
  assert property (@(posedge clk) disable iff (r) p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [6:0] trace [32] = '{7'b1100000, 7'b0101000, 7'b0011010, 7'b0111011, 7'b1110010, 7'b0011011, 7'b1110100, 7'b1001011, 7'b1110001, 7'b1000000, 7'b1011001, 7'b1101001, 7'b0110010, 7'b0100010, 7'b1001001, 7'b0110010, 7'b1101011, 7'b0100010, 7'b1101010, 7'b0011010, 7'b0101011, 7'b1011011, 7'b0000010, 7'b1101001, 7'b1001001, 7'b0110100, 7'b0001010, 7'b1101010, 7'b0000011, 7'b0110111, 7'b0001011, 7'b1110001};
    foreach (trace[i]) begin
      {a, b, c, d, r, v} = trace[i];
      #5 clk = 1; t = i;
      #5 clk = 0;
    end
  end
endmodule
