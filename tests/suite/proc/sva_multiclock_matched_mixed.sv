/*
:name: sva_multiclock_matched_mixed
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
:expected_stdout: @sva_multiclock_matched_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sc; @(posedge c) a ##1 b; endsequence
  assert property (@(posedge d) sc.matched ##1 x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001111011, 10'b0011001101, 10'b0011111010, 10'b0111011111, 10'b0101101001, 10'b0101111111,
      10'b0111100110, 10'b0111101100, 10'b0101110001, 10'b0010011011, 10'b0001111111, 10'b0010011010,
      10'b0001001111, 10'b0110101111, 10'b0010011111, 10'b0101101100, 10'b0101110010, 10'b0110011110,
      10'b0011000000, 10'b0001111000, 10'b0100111010, 10'b0111101110, 10'b0001110011, 10'b0111110111,
      10'b0110110001, 10'b0101101110, 10'b0011011110, 10'b0001011110, 10'b0111101111, 10'b0111111100,
      10'b0001010001, 10'b0111011111, 10'b0111101010, 10'b0010001101, 10'b0001000111, 10'b0001110110,
      10'b0011111110, 10'b0100110110, 10'b0011001001, 10'b0010011011, 10'b0100111011, 10'b0100000011,
      10'b0100111010, 10'b0001111100, 10'b0111011101, 10'b0101011101, 10'b0110011110, 10'b0110010110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
