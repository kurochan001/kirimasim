/*
:name: sva_multiclock_cover_property_until_mixed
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
:expected_stdout: @sva_multiclock_cover_property_until_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover property (@(posedge c) (a |=> @(posedge d) b) until (x ##1 y)) $display("%0d pass", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0101110111, 10'b0110110110, 10'b0101101100, 10'b0101010001, 10'b0100011110, 10'b0101011110,
      10'b0011011100, 10'b0100110110, 10'b0011101110, 10'b0010001100, 10'b0010001110, 10'b0011001110,
      10'b0110101111, 10'b0110010110, 10'b0111111101, 10'b0010011000, 10'b0111101010, 10'b0010110001,
      10'b0101111101, 10'b0110011101, 10'b0100111110, 10'b0100111110, 10'b0010110100, 10'b0001110100,
      10'b0101110110, 10'b0100000100, 10'b0101100110, 10'b0011111001, 10'b0111101110, 10'b0011010010,
      10'b0100101000, 10'b0001010001, 10'b0001001001, 10'b0011010011, 10'b0101111111, 10'b0111010101,
      10'b0011011110, 10'b0100111000, 10'b0011100101, 10'b0111000110, 10'b0010010101, 10'b0111011100,
      10'b0110111000, 10'b0110101010, 10'b0111011111, 10'b0001110000, 10'b0101001000, 10'b0111111101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
