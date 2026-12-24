/*
:name: sva_multiclock_cover_sequence_longer_mixed
:description: the matches of a sequence on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_cover_sequence_longer_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover sequence (@(posedge c) a ##[1:2] b ##1 @(posedge d) x[*2] ##1 y) $display("%0d match", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110111011, 10'b0110111001, 10'b0111111110, 10'b0001000101, 10'b0011111000, 10'b0010010010,
      10'b0011100101, 10'b0001111011, 10'b0101110110, 10'b0001001111, 10'b0001000110, 10'b0100100011,
      10'b0001010110, 10'b0101010010, 10'b0111110101, 10'b0001110111, 10'b0001100111, 10'b0010100100,
      10'b0010100101, 10'b0111110111, 10'b0010110001, 10'b0111101011, 10'b0010011001, 10'b0001001100,
      10'b0011001111, 10'b0001111111, 10'b0001111111, 10'b0100100111, 10'b0111110101, 10'b0010111001,
      10'b0101101110, 10'b0110111100, 10'b0001111100, 10'b0011110001, 10'b0101010110, 10'b0100000000,
      10'b0001110010, 10'b0101110111, 10'b0100110100, 10'b0101011111, 10'b0001001000, 10'b0010101010,
      10'b0001111001, 10'b0110100100, 10'b0010110000, 10'b0110110111, 10'b0001110111, 10'b0110010011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
