/*
:name: sva_local_sequence_local_cover_outer
:description: cover property with assertion local variables, match item calls or sequence methods against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.11 16.13.6 F.4.3 F.5.4 F.5.5
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_local_matrix.py@1
:top_module: top
:expected_stdout: @sva_local_sequence_local_cover_outer.expected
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
  cover property (@(posedge clk) p) $display("%0d pass", t);
  initial begin
    automatic bit [6:0] trace [32] = '{7'b0010001, 7'b1011001, 7'b0000010, 7'b0100011, 7'b1110011, 7'b0001011, 7'b1010010, 7'b0011010, 7'b1100000, 7'b0011000, 7'b0000001, 7'b0001010, 7'b0111011, 7'b1001011, 7'b1110011, 7'b1110001, 7'b1011000, 7'b1001001, 7'b1010000, 7'b0110010, 7'b1101010, 7'b0110011, 7'b0110010, 7'b1001011, 7'b1100000, 7'b0111000, 7'b1001001, 7'b0000010, 7'b0011000, 7'b0101011, 7'b1111010, 7'b1100000};
    foreach (trace[i]) begin
      {a, b, c, d, r, v} = trace[i];
      #5 clk = 1; t = i;
      #5 clk = 0;
    end
  end
endmodule
