/*
:name: sva_multiclock_disable_until_mixed
:description: a disable condition of a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_disable_until_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) (a |=> @(posedge d) b) until (x ##1 y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011000111, 10'b0110011001, 10'b0101101111, 10'b0001001000, 10'b0001000011, 10'b0101110100,
      10'b0100101100, 10'b1101011011, 10'b0100111111, 10'b0111000101, 10'b0101001011, 10'b0111101010,
      10'b1110111110, 10'b0011010010, 10'b0010010110, 10'b0100010111, 10'b0011001010, 10'b0011001110,
      10'b0011001101, 10'b0011011110, 10'b1101110010, 10'b0011101100, 10'b0100010101, 10'b0111101111,
      10'b0101110011, 10'b0111100101, 10'b1001110001, 10'b0011010100, 10'b0001110000, 10'b0110101011,
      10'b0110001111, 10'b0001111000, 10'b0110001100, 10'b0101111001, 10'b0011110110, 10'b0010110000,
      10'b0111100110, 10'b0010111011, 10'b0111101101, 10'b0110100010, 10'b0111111111, 10'b0001000111,
      10'b0100010011, 10'b0101110101, 10'b0100111011, 10'b0100000000, 10'b0111011000, 10'b0100110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
