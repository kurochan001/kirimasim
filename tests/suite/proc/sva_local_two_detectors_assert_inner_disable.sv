/*
:name: sva_local_two_detectors_assert_inner_disable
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
:expected_stdout: @sva_local_two_detectors_assert_inner_disable.expected
*/
module top;
  bit clk, a, b, c, d, r;
  bit [1:0] v;
  int t;
  function automatic void note(int k, int x, int y);
    $display("%0d note %0d %0d %0d", t, k, x, y);
  endfunction
  sequence e_ab;
    @(posedge clk) a ##1 b;
  endsequence
  sequence e_cd;
    @(posedge clk) c ##1 d;
  endsequence
  property p;
    @(posedge clk) c |-> e_ab.triggered || e_cd.matched;
  endproperty
  assert property (disable iff (r) p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [6:0] trace [32] = '{7'b1100000, 7'b1110010, 7'b1101001, 7'b0111011, 7'b1011001, 7'b1110011, 7'b1011110, 7'b1101001, 7'b1111010, 7'b1010001, 7'b1100011, 7'b1001010, 7'b0011001, 7'b0010011, 7'b1110000, 7'b0111101, 7'b0011001, 7'b1101000, 7'b1100010, 7'b1100000, 7'b1010010, 7'b0100100, 7'b1110011, 7'b0101010, 7'b0011001, 7'b1111001, 7'b1011000, 7'b1001011, 7'b1100010, 7'b1000001, 7'b1011001, 7'b0100001};
    foreach (trace[i]) begin
      {a, b, c, d, r, v} = trace[i];
      #5 clk = 1; t = i;
      #5 clk = 0;
    end
  end
endmodule
