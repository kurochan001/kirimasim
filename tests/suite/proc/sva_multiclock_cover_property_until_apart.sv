/*
:name: sva_multiclock_cover_property_until_apart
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
:expected_stdout: @sva_multiclock_cover_property_until_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover property (@(posedge c) (a |=> @(posedge d) b) until (x ##1 y)) $display("%0d pass", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100111100, 10'b0001001100, 10'b0100111000, 10'b0010111011, 10'b0100010000, 10'b0100111111,
      10'b0100111010, 10'b0100001011, 10'b0001100111, 10'b0001111000, 10'b0010111110, 10'b0010110111,
      10'b0001011001, 10'b0001100010, 10'b0001011011, 10'b0010110110, 10'b0010000111, 10'b0010010111,
      10'b0100110000, 10'b0010111111, 10'b0010111101, 10'b0001111110, 10'b0010101011, 10'b0100110000,
      10'b0001101011, 10'b0100100010, 10'b0100100010, 10'b0100101101, 10'b0001100100, 10'b0100101111,
      10'b0100011101, 10'b0001010111, 10'b0100100010, 10'b0001001100, 10'b0010111101, 10'b0001100110,
      10'b0001101100, 10'b0010100111, 10'b0010111100, 10'b0100101000, 10'b0010110110, 10'b0100000010,
      10'b0010110000, 10'b0100111010, 10'b0100110011, 10'b0010001011, 10'b0100011111, 10'b0010010000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
