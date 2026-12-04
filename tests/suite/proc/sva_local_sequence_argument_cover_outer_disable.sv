/*
:name: sva_local_sequence_argument_cover_outer_disable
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
:expected_stdout: @sva_local_sequence_argument_cover_outer_disable.expected
*/
module top;
  bit clk, a, b, c, d, r;
  bit [1:0] v;
  int t;
  function automatic void note(int k, int x, int y);
    $display("%0d note %0d %0d %0d", t, k, x, y);
  endfunction
  sequence s_arg(local input bit [1:0] y);
    (b, y = y + v) ##1 (v == y);
  endsequence
  property p;
    bit [1:0] x;
    (a, x = v) |-> s_arg(x);
  endproperty
  cover property (@(posedge clk) disable iff (r) p) $display("%0d pass", t);
  initial begin
    automatic bit [6:0] trace [32] = '{7'b1100010, 7'b1000001, 7'b0001011, 7'b0011000, 7'b0111010, 7'b0011011, 7'b0110001, 7'b0010011, 7'b0001001, 7'b1001001, 7'b0010011, 7'b1110011, 7'b1110001, 7'b0100010, 7'b0101110, 7'b1111000, 7'b0000011, 7'b1001010, 7'b0111001, 7'b0100010, 7'b0100111, 7'b1101000, 7'b1000001, 7'b0010010, 7'b1101001, 7'b0010001, 7'b1100001, 7'b1111000, 7'b1001010, 7'b1001100, 7'b0111000, 7'b1111011};
    foreach (trace[i]) begin
      {a, b, c, d, r, v} = trace[i];
      #5 clk = 1; t = i;
      #5 clk = 0;
    end
  end
endmodule
