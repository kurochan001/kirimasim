/*
:name: sva_multiclock_triggered_later_apart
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
:expected_stdout: @sva_multiclock_triggered_later_apart.expected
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
      10'b0100010010, 10'b0100110010, 10'b0100110001, 10'b0001110111, 10'b0010111100, 10'b0001001111,
      10'b0010111110, 10'b0100110110, 10'b0010011111, 10'b0010111111, 10'b0010000110, 10'b0100110110,
      10'b0100011100, 10'b0100101110, 10'b0100011100, 10'b0100010110, 10'b0010100010, 10'b0100100111,
      10'b0001111010, 10'b0001011001, 10'b0010111010, 10'b0001000111, 10'b0001110000, 10'b0100111010,
      10'b0010001010, 10'b0001110000, 10'b0001101010, 10'b0001001111, 10'b0001111100, 10'b0100010100,
      10'b0010010110, 10'b0100100111, 10'b0001011000, 10'b0010000011, 10'b0010110101, 10'b0001011111,
      10'b0001111001, 10'b0010100100, 10'b0010010001, 10'b0001111110, 10'b0010100001, 10'b0001000110,
      10'b0010000011, 10'b0010101100, 10'b0100101011, 10'b0010111011, 10'b0010011011, 10'b0010011000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
