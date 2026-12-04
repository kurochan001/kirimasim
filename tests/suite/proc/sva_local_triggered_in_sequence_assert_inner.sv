/*
:name: sva_local_triggered_in_sequence_assert_inner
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
:expected_stdout: @sva_local_triggered_in_sequence_assert_inner.expected
*/
module top;
  bit clk, a, b, c, d, r;
  bit [1:0] v;
  int t;
  function automatic void note(int k, int x, int y);
    $display("%0d note %0d %0d %0d", t, k, x, y);
  endfunction
  sequence e_cd;
    @(posedge clk) c ##1 d;
  endsequence
  property p;
    @(posedge clk) a ##1 e_cd.triggered ##1 b |-> d;
  endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [6:0] trace [32] = '{7'b1001011, 7'b1110011, 7'b1000010, 7'b0011011, 7'b1011001, 7'b1010010, 7'b1000011, 7'b1111010, 7'b1000010, 7'b0111010, 7'b0101010, 7'b1110011, 7'b0100011, 7'b1100000, 7'b0100001, 7'b0111000, 7'b1111001, 7'b0101011, 7'b0111010, 7'b0001010, 7'b0111001, 7'b1100000, 7'b1001001, 7'b1111011, 7'b0101000, 7'b1011010, 7'b0001011, 7'b0001001, 7'b1111011, 7'b1011011, 7'b0011001, 7'b0010001};
    foreach (trace[i]) begin
      {a, b, c, d, r, v} = trace[i];
      #5 clk = 1; t = i;
      #5 clk = 0;
    end
  end
endmodule
