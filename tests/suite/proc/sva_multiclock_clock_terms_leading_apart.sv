/*
:name: sva_multiclock_clock_terms_leading_apart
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
:expected_stdout: @sva_multiclock_clock_terms_leading_apart.expected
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
      10'b0100011110, 10'b0100001110, 10'b0010011101, 10'b0100100100, 10'b0001010111, 10'b0010111010,
      10'b0010100110, 10'b0010111110, 10'b0100100010, 10'b0010011011, 10'b0100000101, 10'b0100101101,
      10'b0100001110, 10'b0100101101, 10'b0100101000, 10'b0001111110, 10'b0010001001, 10'b0100111101,
      10'b0010111011, 10'b0010001001, 10'b0100110111, 10'b0010010111, 10'b0100011101, 10'b0001110101,
      10'b0010011010, 10'b0010000000, 10'b0100110110, 10'b0001011110, 10'b0001111000, 10'b0010111000,
      10'b0100100101, 10'b0100011110, 10'b0100001100, 10'b0100110101, 10'b0010110010, 10'b0010110010,
      10'b0010111111, 10'b0010000010, 10'b0100010100, 10'b0010001101, 10'b0010111100, 10'b0100111111,
      10'b0100111001, 10'b0010011011, 10'b0010011110, 10'b0001101011, 10'b0001001111, 10'b0100011011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
