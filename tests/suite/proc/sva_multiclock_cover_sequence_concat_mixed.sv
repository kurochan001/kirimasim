/*
:name: sva_multiclock_cover_sequence_concat_mixed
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
:expected_stdout: @sva_multiclock_cover_sequence_concat_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover sequence (@(posedge c) a ##1 @(posedge d) b) $display("%0d match", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001101101, 10'b0110010110, 10'b0010100000, 10'b0011110010, 10'b0101101011, 10'b0111111111,
      10'b0111111011, 10'b0111100110, 10'b0010110001, 10'b0011101100, 10'b0100011110, 10'b0111011110,
      10'b0011110100, 10'b0010111000, 10'b0111110101, 10'b0101100111, 10'b0111111000, 10'b0010001011,
      10'b0100111100, 10'b0001101000, 10'b0111011010, 10'b0111111111, 10'b0111011010, 10'b0011001100,
      10'b0100101000, 10'b0100000101, 10'b0110111001, 10'b0101011000, 10'b0111011000, 10'b0011110011,
      10'b0010111111, 10'b0110001101, 10'b0001111101, 10'b0110100100, 10'b0001100100, 10'b0010101100,
      10'b0001111010, 10'b0010110011, 10'b0110011100, 10'b0111011011, 10'b0110010011, 10'b0110011001,
      10'b0101101100, 10'b0010011010, 10'b0111101111, 10'b0101110110, 10'b0011001110, 10'b0100011000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
