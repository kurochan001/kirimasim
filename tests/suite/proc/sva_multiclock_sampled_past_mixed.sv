/*
:name: sva_multiclock_sampled_past_mixed
:description: sampled value functions on the clocks that flow to them, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_sampled_past_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |-> $past(b) ##1 @(posedge d) $past(x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111111010, 10'b0010110100, 10'b0001100011, 10'b0111111001, 10'b0010111001, 10'b0011111100,
      10'b0001001011, 10'b0001010000, 10'b0101110001, 10'b0111010100, 10'b0001111000, 10'b0001101011,
      10'b0011111000, 10'b0010110010, 10'b0101001000, 10'b0110010011, 10'b0100111100, 10'b0111010001,
      10'b0111101011, 10'b0010101100, 10'b0010101000, 10'b0111011110, 10'b0101011000, 10'b0100111110,
      10'b0001110111, 10'b0110010111, 10'b0010110100, 10'b0110111001, 10'b0010000000, 10'b0001011100,
      10'b0101111000, 10'b0011001100, 10'b0111101010, 10'b0100111010, 10'b0100101011, 10'b0101110000,
      10'b0110111100, 10'b0110000111, 10'b0101111111, 10'b0001001101, 10'b0001001001, 10'b0101011110,
      10'b0010101000, 10'b0011001001, 10'b0011110100, 10'b0100010001, 10'b0001001101, 10'b0100111111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
