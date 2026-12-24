/*
:name: sva_multiclock_clock_terms_leading_mixed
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
:expected_stdout: @sva_multiclock_clock_terms_leading_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  bit sel;
  wire d1 = d && sel, d2 = d && !sel;
  always @(negedge d) sel = !sel;
  assert property (@(posedge d1 or posedge d2) a ##1 @(posedge c) b |=> @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100011100, 10'b0011101000, 10'b0111100001, 10'b0010000011, 10'b0110000110, 10'b0110011100,
      10'b0111001001, 10'b0110011100, 10'b0111011100, 10'b0011011000, 10'b0011110110, 10'b0101000010,
      10'b0011101111, 10'b0110000101, 10'b0111100110, 10'b0110100010, 10'b0011110110, 10'b0001010010,
      10'b0101100000, 10'b0110010101, 10'b0111000000, 10'b0001001111, 10'b0100101000, 10'b0110111110,
      10'b0110110111, 10'b0100000111, 10'b0010011000, 10'b0010010010, 10'b0100010010, 10'b0101111110,
      10'b0111011100, 10'b0010001010, 10'b0010011110, 10'b0101101011, 10'b0100101001, 10'b0010110000,
      10'b0111110001, 10'b0001101010, 10'b0011111111, 10'b0001111101, 10'b0100011101, 10'b0101110101,
      10'b0001100000, 10'b0110001101, 10'b0101011101, 10'b0011111111, 10'b0011000100, 10'b0001101100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
