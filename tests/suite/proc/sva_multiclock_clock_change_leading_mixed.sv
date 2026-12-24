/*
:name: sva_multiclock_clock_change_leading_mixed
:description: one form of the leading clock, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clock_change_leading_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  bit dt;
  always @(posedge d) dt = !dt;
  assert property (@(dt) a ##1 @(posedge c) b |=> @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011000111, 10'b0111110100, 10'b0011110110, 10'b0100111011, 10'b0010010011, 10'b0111010001,
      10'b0111111001, 10'b0001101001, 10'b0001111110, 10'b0111011010, 10'b0011111111, 10'b0010101101,
      10'b0110100000, 10'b0111000111, 10'b0010111101, 10'b0001110000, 10'b0111011001, 10'b0001010110,
      10'b0100011101, 10'b0010111001, 10'b0100101111, 10'b0101101101, 10'b0110011101, 10'b0001101000,
      10'b0101011001, 10'b0111101010, 10'b0111001110, 10'b0001111100, 10'b0100111011, 10'b0010111001,
      10'b0011100111, 10'b0010101010, 10'b0110001101, 10'b0010111101, 10'b0110111011, 10'b0010110010,
      10'b0110011101, 10'b0100110101, 10'b0110110000, 10'b0001100111, 10'b0111101011, 10'b0010000001,
      10'b0010011111, 10'b0111100010, 10'b0010110000, 10'b0101011100, 10'b0101011010, 10'b0001101010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
