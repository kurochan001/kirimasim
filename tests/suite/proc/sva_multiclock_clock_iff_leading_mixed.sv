/*
:name: sva_multiclock_clock_iff_leading_mixed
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
:expected_stdout: @sva_multiclock_clock_iff_leading_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge any iff gate) a ##1 @(posedge c) b |=> @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111101000, 10'b0101111001, 10'b0010101111, 10'b0001100110, 10'b0110011100, 10'b0101011100,
      10'b0101011011, 10'b0001001111, 10'b0001110001, 10'b0111101100, 10'b0110010011, 10'b0011101110,
      10'b0011110000, 10'b0111011000, 10'b0100110011, 10'b0011010011, 10'b0111110001, 10'b0110101010,
      10'b0100101101, 10'b0111100001, 10'b0101110011, 10'b0001101100, 10'b0101110010, 10'b0001110110,
      10'b0100001110, 10'b0001011110, 10'b0100111011, 10'b0111110111, 10'b0111001011, 10'b0010011111,
      10'b0110001111, 10'b0001111111, 10'b0101010100, 10'b0011110101, 10'b0010001001, 10'b0111010101,
      10'b0111011010, 10'b0011110001, 10'b0010011100, 10'b0001011101, 10'b0001101100, 10'b0111001100,
      10'b0010110111, 10'b0010000010, 10'b0111101001, 10'b0111111011, 10'b0111101101, 10'b0111101010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
