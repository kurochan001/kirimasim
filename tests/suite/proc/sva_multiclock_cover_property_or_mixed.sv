/*
:name: sva_multiclock_cover_property_or_mixed
:description: the successes of a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_cover_property_or_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover property (@(posedge c) (a ##1 @(posedge d) b) or (x ##1 y)) $display("%0d pass", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011101111, 10'b0010000011, 10'b0110101101, 10'b0011110110, 10'b0101001101, 10'b0101111110,
      10'b0101100111, 10'b0111000100, 10'b0001001000, 10'b0001110000, 10'b0010011111, 10'b0101010110,
      10'b0110010111, 10'b0100011110, 10'b0100110011, 10'b0011110011, 10'b0111100011, 10'b0110011100,
      10'b0010101100, 10'b0011010100, 10'b0010100111, 10'b0110101001, 10'b0001100101, 10'b0100111010,
      10'b0101101101, 10'b0011111111, 10'b0111010011, 10'b0110011001, 10'b0110110010, 10'b0011110000,
      10'b0010110011, 10'b0100010010, 10'b0111000101, 10'b0111111110, 10'b0101011000, 10'b0010100100,
      10'b0001010011, 10'b0001110000, 10'b0110101010, 10'b0110110001, 10'b0101110101, 10'b0001111000,
      10'b0001111111, 10'b0101111101, 10'b0100101011, 10'b0101111111, 10'b0100011101, 10'b0100000011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
