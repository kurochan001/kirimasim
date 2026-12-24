/*
:name: sva_multiclock_cover_sequence_paren_mixed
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
:expected_stdout: @sva_multiclock_cover_sequence_paren_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover sequence (@(posedge c) (a ##1 @(posedge d) b) ##1 x) $display("%0d match", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111000101, 10'b0010011101, 10'b0001010001, 10'b0110010001, 10'b0111011001, 10'b0001111111,
      10'b0100111110, 10'b0011110100, 10'b0011111101, 10'b0100111100, 10'b0110111110, 10'b0111011010,
      10'b0001101010, 10'b0101100111, 10'b0101100000, 10'b0101011000, 10'b0101011111, 10'b0001010011,
      10'b0010101010, 10'b0110101111, 10'b0101111011, 10'b0100010101, 10'b0010110110, 10'b0010111111,
      10'b0010101011, 10'b0100011001, 10'b0110000110, 10'b0010100010, 10'b0111000000, 10'b0110100000,
      10'b0100111010, 10'b0001111111, 10'b0100011001, 10'b0101000100, 10'b0100101111, 10'b0010001111,
      10'b0110111010, 10'b0111000111, 10'b0010101110, 10'b0100010111, 10'b0010101111, 10'b0001001100,
      10'b0110101111, 10'b0100001111, 10'b0010111011, 10'b0110110101, 10'b0110011101, 10'b0100000000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
