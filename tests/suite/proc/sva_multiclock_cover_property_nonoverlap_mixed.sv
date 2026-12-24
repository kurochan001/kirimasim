/*
:name: sva_multiclock_cover_property_nonoverlap_mixed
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
:expected_stdout: @sva_multiclock_cover_property_nonoverlap_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover property (@(posedge c) a |=> @(posedge d) b) $display("%0d pass", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011010111, 10'b0010101100, 10'b0110111000, 10'b0011111101, 10'b0110000101, 10'b0010111000,
      10'b0101110000, 10'b0011100001, 10'b0010101001, 10'b0010110011, 10'b0110100110, 10'b0110110110,
      10'b0010011000, 10'b0100000011, 10'b0100110111, 10'b0001111000, 10'b0100010101, 10'b0110010101,
      10'b0111101110, 10'b0100110111, 10'b0101111110, 10'b0110011110, 10'b0100111101, 10'b0001111101,
      10'b0110010100, 10'b0110110101, 10'b0101110100, 10'b0111111100, 10'b0111110100, 10'b0011111111,
      10'b0111011010, 10'b0001111110, 10'b0001011101, 10'b0011111100, 10'b0011100001, 10'b0101111110,
      10'b0101011101, 10'b0101011111, 10'b0010011111, 10'b0010111111, 10'b0111100101, 10'b0011000110,
      10'b0010101100, 10'b0111001101, 10'b0101010011, 10'b0101011111, 10'b0111010101, 10'b0010110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
