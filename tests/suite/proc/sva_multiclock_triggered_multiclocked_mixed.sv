/*
:name: sva_multiclock_triggered_multiclocked_mixed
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
:expected_stdout: @sva_multiclock_triggered_multiclocked_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence m; @(posedge c) a ##1 @(posedge d) b; endsequence
  assert property (@(posedge d) m.triggered |-> x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001101100, 10'b0110001000, 10'b0110111011, 10'b0110000101, 10'b0010011101, 10'b0001111001,
      10'b0111111101, 10'b0100011100, 10'b0001000010, 10'b0011011000, 10'b0110110101, 10'b0001001000,
      10'b0001101011, 10'b0101111100, 10'b0110101100, 10'b0010110110, 10'b0100110111, 10'b0111111000,
      10'b0010101110, 10'b0111110001, 10'b0010111000, 10'b0001100010, 10'b0001110111, 10'b0100101011,
      10'b0001001101, 10'b0111111011, 10'b0101101111, 10'b0001001110, 10'b0010011000, 10'b0110101000,
      10'b0011010001, 10'b0010010111, 10'b0100110110, 10'b0100011111, 10'b0001110010, 10'b0010100110,
      10'b0110110100, 10'b0100011110, 10'b0101011111, 10'b0010000111, 10'b0110100011, 10'b0001111110,
      10'b0011101010, 10'b0001111111, 10'b0100011010, 10'b0010101111, 10'b0110101100, 10'b0010010111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
