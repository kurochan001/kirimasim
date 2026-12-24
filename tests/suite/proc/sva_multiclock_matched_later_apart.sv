/*
:name: sva_multiclock_matched_later_apart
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
:expected_stdout: @sva_multiclock_matched_later_apart.expected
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
      10'b0010110001, 10'b0010101110, 10'b0001001110, 10'b0001101111, 10'b0100111100, 10'b0100100111,
      10'b0001110110, 10'b0100000001, 10'b0100100101, 10'b0100101001, 10'b0100100001, 10'b0100010010,
      10'b0100010110, 10'b0010111101, 10'b0001111000, 10'b0100110101, 10'b0010101000, 10'b0010110000,
      10'b0010111110, 10'b0010100111, 10'b0001011111, 10'b0010111100, 10'b0100000100, 10'b0100111100,
      10'b0100110110, 10'b0100011110, 10'b0100111001, 10'b0010111110, 10'b0010101111, 10'b0010111001,
      10'b0010110100, 10'b0100101111, 10'b0001111111, 10'b0010011100, 10'b0010011101, 10'b0001101101,
      10'b0001111001, 10'b0001111110, 10'b0100110100, 10'b0010111000, 10'b0100110100, 10'b0010110000,
      10'b0100110000, 10'b0100110010, 10'b0100111100, 10'b0010101011, 10'b0100010111, 10'b0010001101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
