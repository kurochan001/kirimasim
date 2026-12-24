/*
:name: sva_multiclock_matched_same_clock_mixed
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
:expected_stdout: @sva_multiclock_matched_same_clock_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sc; @(posedge c) a ##1 b; endsequence
  assert property (@(posedge c) a ##1 @(posedge c) sc.matched ##1 @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100111001, 10'b0110011010, 10'b0110010101, 10'b0001111111, 10'b0110001011, 10'b0101101111,
      10'b0110011100, 10'b0110011000, 10'b0100011101, 10'b0110011111, 10'b0011010000, 10'b0101110110,
      10'b0001111101, 10'b0001101000, 10'b0110001011, 10'b0011100000, 10'b0010010100, 10'b0100011100,
      10'b0111100101, 10'b0101011100, 10'b0010101000, 10'b0011111011, 10'b0111111110, 10'b0110110101,
      10'b0110111001, 10'b0011111001, 10'b0110011110, 10'b0111001101, 10'b0011111011, 10'b0100111101,
      10'b0001111110, 10'b0011101111, 10'b0110111000, 10'b0110011101, 10'b0111110111, 10'b0001110111,
      10'b0110110010, 10'b0011010101, 10'b0100100001, 10'b0100001101, 10'b0110011010, 10'b0100010000,
      10'b0001110100, 10'b0111011001, 10'b0010011010, 10'b0001111110, 10'b0111110111, 10'b0100101100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
