/*
:name: sva_multiclock_until_mixed
:description: a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_until_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a |=> @(posedge d) b) until (x ##1 y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010011000, 10'b0111001001, 10'b0011100000, 10'b0011110101, 10'b0100111000, 10'b0011000011,
      10'b0111111100, 10'b0110011011, 10'b0001100110, 10'b0110010010, 10'b0101011011, 10'b0101010101,
      10'b0110011110, 10'b0011001111, 10'b0111110010, 10'b0111110111, 10'b0110010010, 10'b0111111100,
      10'b0001111100, 10'b0100110111, 10'b0110101010, 10'b0011011001, 10'b0010111110, 10'b0111111111,
      10'b0101100011, 10'b0101001001, 10'b0100111101, 10'b0111010110, 10'b0100011000, 10'b0010011001,
      10'b0011100111, 10'b0101111110, 10'b0110110100, 10'b0100010101, 10'b0110111111, 10'b0001111100,
      10'b0100111110, 10'b0111111101, 10'b0111010000, 10'b0111101011, 10'b0111011111, 10'b0010011011,
      10'b0100110010, 10'b0111100000, 10'b0110101011, 10'b0011011111, 10'b0010101100, 10'b0111011100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
