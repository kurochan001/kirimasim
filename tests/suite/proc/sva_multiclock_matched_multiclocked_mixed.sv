/*
:name: sva_multiclock_matched_multiclocked_mixed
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
:expected_stdout: @sva_multiclock_matched_multiclocked_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence m; @(posedge c) a ##1 @(posedge d) b; endsequence
  assert property (@(posedge e) m.matched ##1 x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100110011, 10'b0010111111, 10'b0100000000, 10'b0001111111, 10'b0100100010, 10'b0111011001,
      10'b0100101011, 10'b0110101100, 10'b0100100011, 10'b0100111101, 10'b0111101110, 10'b0100100001,
      10'b0111101001, 10'b0101101111, 10'b0110100010, 10'b0111001111, 10'b0111110101, 10'b0100100110,
      10'b0011101101, 10'b0011111010, 10'b0001110100, 10'b0011110001, 10'b0011000100, 10'b0101001100,
      10'b0110111011, 10'b0110100111, 10'b0100010000, 10'b0111000010, 10'b0001011011, 10'b0100110111,
      10'b0110010111, 10'b0110101100, 10'b0101111010, 10'b0101001000, 10'b0110110101, 10'b0111111110,
      10'b0100111110, 10'b0101111011, 10'b0100101010, 10'b0001111111, 10'b0111010000, 10'b0010000010,
      10'b0001110100, 10'b0100101000, 10'b0011001001, 10'b0001111000, 10'b0100001111, 10'b0010100011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
