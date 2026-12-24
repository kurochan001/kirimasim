/*
:name: sva_multiclock_clock_terms_mixed
:description: one form of the second clock, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clock_terms_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  bit sel;
  wire d1 = d && sel, d2 = d && !sel;
  always @(negedge d) sel = !sel;
  assert property (@(posedge c) a ##1 @(posedge d1 or posedge d2) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001100100, 10'b0100011001, 10'b0011011010, 10'b0011001100, 10'b0101010001, 10'b0011111100,
      10'b0011011001, 10'b0100101111, 10'b0001011000, 10'b0100100011, 10'b0101110111, 10'b0110100100,
      10'b0011010111, 10'b0011000010, 10'b0101100111, 10'b0010010111, 10'b0111111011, 10'b0010011111,
      10'b0011000000, 10'b0011111111, 10'b0100101110, 10'b0110110000, 10'b0010111011, 10'b0101001011,
      10'b0001101111, 10'b0111100110, 10'b0001110000, 10'b0010101111, 10'b0101110101, 10'b0101001011,
      10'b0001011101, 10'b0110110001, 10'b0111011010, 10'b0011000100, 10'b0100001100, 10'b0001100000,
      10'b0101101000, 10'b0101101111, 10'b0100011011, 10'b0010101110, 10'b0001111011, 10'b0110010101,
      10'b0110110101, 10'b0100001110, 10'b0101101100, 10'b0001011000, 10'b0010001101, 10'b0100000110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
