/*
:name: sva_multiclock_matched_later_mixed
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
:expected_stdout: @sva_multiclock_matched_later_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sc; @(posedge c) a ##1 b; endsequence
  assert property (@(posedge c) x |=> @(posedge d) sc.matched ##0 y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111010001, 10'b0011011010, 10'b0001011001, 10'b0010111011, 10'b0011100101, 10'b0100101100,
      10'b0010101101, 10'b0110010000, 10'b0010001100, 10'b0111111011, 10'b0100011011, 10'b0100111110,
      10'b0110010110, 10'b0101001001, 10'b0110110110, 10'b0101111010, 10'b0101010111, 10'b0100011010,
      10'b0001001110, 10'b0111110001, 10'b0011011011, 10'b0111101110, 10'b0110111101, 10'b0011000101,
      10'b0011010101, 10'b0110110100, 10'b0011011001, 10'b0010011000, 10'b0100111010, 10'b0101010101,
      10'b0010010110, 10'b0010101011, 10'b0101100100, 10'b0110011010, 10'b0111111111, 10'b0101100101,
      10'b0001110111, 10'b0100101110, 10'b0010010000, 10'b0010110101, 10'b0101111001, 10'b0110100100,
      10'b0110111001, 10'b0001010011, 10'b0111011000, 10'b0100011100, 10'b0100111110, 10'b0110001101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
