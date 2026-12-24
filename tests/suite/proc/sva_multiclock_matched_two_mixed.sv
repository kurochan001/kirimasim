/*
:name: sva_multiclock_matched_two_mixed
:description: a sequence method between clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_matched_two_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sc; @(posedge c) a ##1 b; endsequence
  sequence sd; @(posedge d) a ##1 b; endsequence
  assert property (@(posedge e) sc.matched && !sd.matched |-> x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110010101, 10'b0111110100, 10'b0111001101, 10'b0110110110, 10'b0001001110, 10'b0111110111,
      10'b0001111010, 10'b0011001001, 10'b0111101100, 10'b0110001000, 10'b0101001000, 10'b0001101101,
      10'b0010101000, 10'b0001111001, 10'b0101011010, 10'b0110110010, 10'b0101111111, 10'b0110111101,
      10'b0111101110, 10'b0111101001, 10'b0111101010, 10'b0110110101, 10'b0111010000, 10'b0010001101,
      10'b0001010110, 10'b0111010001, 10'b0100111000, 10'b0111010100, 10'b0110111001, 10'b0101010111,
      10'b0001101111, 10'b0101100111, 10'b0110011110, 10'b0011101001, 10'b0100011100, 10'b0110110110,
      10'b0011101010, 10'b0011111110, 10'b0011100111, 10'b0100111001, 10'b0100111001, 10'b0100111010,
      10'b0111011100, 10'b0100110000, 10'b0001111010, 10'b0011111100, 10'b0011101101, 10'b0001001110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
