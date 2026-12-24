/*
:name: sva_multiclock_clock_negedge_leading_mixed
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
:expected_stdout: @sva_multiclock_clock_negedge_leading_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  wire dn = !d;
  assert property (@(negedge dn) a ##1 @(posedge c) b |=> @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111110000, 10'b0001000110, 10'b0100111001, 10'b0100101110, 10'b0100010001, 10'b0010100000,
      10'b0101111111, 10'b0110010001, 10'b0010011011, 10'b0001111000, 10'b0111000001, 10'b0011000111,
      10'b0111110101, 10'b0101111001, 10'b0110011011, 10'b0010111000, 10'b0010101111, 10'b0011111001,
      10'b0011010100, 10'b0110001100, 10'b0100001010, 10'b0100000100, 10'b0110110100, 10'b0011111010,
      10'b0010111010, 10'b0010110111, 10'b0110100100, 10'b0010100001, 10'b0111001000, 10'b0110011110,
      10'b0110010000, 10'b0111110111, 10'b0010111011, 10'b0111001010, 10'b0010000100, 10'b0011101011,
      10'b0011011101, 10'b0011101111, 10'b0001011101, 10'b0001101001, 10'b0111101101, 10'b0011111100,
      10'b0110101011, 10'b0111110100, 10'b0010111110, 10'b0001101011, 10'b0001111100, 10'b0011101100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
