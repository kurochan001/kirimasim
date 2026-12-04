/*
:name: sva_local_triggered_assert_inner_disable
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
:expected_stdout: @sva_local_triggered_assert_inner_disable.expected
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
  property p;
    @(posedge clk) c |-> e_ab.triggered;
  endproperty
  assert property (disable iff (r) p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [6:0] trace [32] = '{7'b1011001, 7'b0111011, 7'b1011001, 7'b1001010, 7'b0010001, 7'b1110100, 7'b0110001, 7'b1010011, 7'b1111100, 7'b1101000, 7'b0010011, 7'b0011010, 7'b1111010, 7'b0110000, 7'b0101000, 7'b1111011, 7'b0101011, 7'b0101010, 7'b1000011, 7'b0011000, 7'b0010000, 7'b1011000, 7'b1000011, 7'b0110010, 7'b1001110, 7'b0100001, 7'b0111011, 7'b1111010, 7'b1111010, 7'b0100000, 7'b1011011, 7'b1001001};
    foreach (trace[i]) begin
      {a, b, c, d, r, v} = trace[i];
      #5 clk = 1; t = i;
      #5 clk = 0;
    end
  end
endmodule
