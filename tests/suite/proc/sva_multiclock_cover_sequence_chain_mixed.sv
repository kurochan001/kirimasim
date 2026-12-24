/*
:name: sva_multiclock_cover_sequence_chain_mixed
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
:expected_stdout: @sva_multiclock_cover_sequence_chain_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover sequence (@(posedge c) a ##1 @(posedge d) b ##1 @(posedge e) x) $display("%0d match", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110101100, 10'b0101011001, 10'b0101011001, 10'b0100111000, 10'b0110110001, 10'b0111011010,
      10'b0110001111, 10'b0011001010, 10'b0001100100, 10'b0011111000, 10'b0011010100, 10'b0110110010,
      10'b0011010111, 10'b0001111001, 10'b0001011101, 10'b0111001010, 10'b0110011101, 10'b0100010001,
      10'b0001011111, 10'b0110100111, 10'b0100110000, 10'b0101001100, 10'b0110111010, 10'b0010010110,
      10'b0010110110, 10'b0111110101, 10'b0100111100, 10'b0001110101, 10'b0011111000, 10'b0100110110,
      10'b0101000100, 10'b0001110011, 10'b0111111010, 10'b0111011001, 10'b0001011001, 10'b0011101000,
      10'b0011101000, 10'b0001111111, 10'b0100010100, 10'b0100101001, 10'b0110100010, 10'b0101101100,
      10'b0111100110, 10'b0101111111, 10'b0011001101, 10'b0001101110, 10'b0011101101, 10'b0001100110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
