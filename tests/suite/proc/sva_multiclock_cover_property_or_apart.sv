/*
:name: sva_multiclock_cover_property_or_apart
:description: the successes of a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_cover_property_or_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover property (@(posedge c) (a ##1 @(posedge d) b) or (x ##1 y)) $display("%0d pass", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001101011, 10'b0100000110, 10'b0100001101, 10'b0100110101, 10'b0100010000, 10'b0100011000,
      10'b0100000111, 10'b0010111100, 10'b0100010010, 10'b0001001100, 10'b0010011111, 10'b0100101001,
      10'b0100111010, 10'b0001101110, 10'b0010010011, 10'b0100001010, 10'b0100110010, 10'b0100011001,
      10'b0100110110, 10'b0010110100, 10'b0001111100, 10'b0001000100, 10'b0010010110, 10'b0001011101,
      10'b0100000101, 10'b0010111100, 10'b0001000111, 10'b0001101111, 10'b0010010010, 10'b0001111000,
      10'b0100011101, 10'b0001010001, 10'b0010011111, 10'b0010000100, 10'b0100111111, 10'b0010111101,
      10'b0100000100, 10'b0010001101, 10'b0001001100, 10'b0100111001, 10'b0010011110, 10'b0100001111,
      10'b0010011110, 10'b0001100100, 10'b0001101111, 10'b0001100011, 10'b0001001010, 10'b0010111101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
