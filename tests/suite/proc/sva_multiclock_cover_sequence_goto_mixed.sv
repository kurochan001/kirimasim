/*
:name: sva_multiclock_cover_sequence_goto_mixed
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
:expected_stdout: @sva_multiclock_cover_sequence_goto_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover sequence (@(posedge c) a[->2] ##1 @(posedge d) b[->1]) $display("%0d match", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111110110, 10'b0110011100, 10'b0010001100, 10'b0001100101, 10'b0111101011, 10'b0110101101,
      10'b0011000010, 10'b0111000011, 10'b0110111100, 10'b0010011011, 10'b0101011101, 10'b0100100000,
      10'b0110001011, 10'b0110100101, 10'b0010101111, 10'b0001100011, 10'b0001101100, 10'b0100000000,
      10'b0001010111, 10'b0100010101, 10'b0011000001, 10'b0100111110, 10'b0101111101, 10'b0110110111,
      10'b0011011110, 10'b0001101011, 10'b0111100110, 10'b0011000010, 10'b0111110001, 10'b0111011101,
      10'b0011111100, 10'b0010100101, 10'b0110101001, 10'b0011111110, 10'b0010101000, 10'b0001001101,
      10'b0111110110, 10'b0001010111, 10'b0001011101, 10'b0011111011, 10'b0011101100, 10'b0010110100,
      10'b0110001110, 10'b0011011100, 10'b0100011011, 10'b0010110011, 10'b0100100110, 10'b0101110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
