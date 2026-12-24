/*
:name: sva_multiclock_triggered_later_mixed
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
:expected_stdout: @sva_multiclock_triggered_later_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence m; @(posedge c) a ##1 @(posedge d) b; endsequence
  assert property (@(posedge c) x |=> @(posedge d) m.triggered) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111101100, 10'b0011010011, 10'b0110111000, 10'b0111001101, 10'b0010001100, 10'b0011001010,
      10'b0011100011, 10'b0110001001, 10'b0011001011, 10'b0110110001, 10'b0010111000, 10'b0010101110,
      10'b0101111100, 10'b0110100101, 10'b0001110101, 10'b0010101010, 10'b0101001111, 10'b0111011110,
      10'b0110111011, 10'b0010111111, 10'b0011011100, 10'b0001010010, 10'b0101110110, 10'b0101011100,
      10'b0010111110, 10'b0110100011, 10'b0001111111, 10'b0101011111, 10'b0101100100, 10'b0111010000,
      10'b0110101010, 10'b0101111010, 10'b0001010110, 10'b0101110110, 10'b0101011110, 10'b0110010111,
      10'b0010100110, 10'b0010110101, 10'b0100010111, 10'b0011111011, 10'b0010010001, 10'b0001011111,
      10'b0101101001, 10'b0111101010, 10'b0111010000, 10'b0011111111, 10'b0110111000, 10'b0100011010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
