/*
:name: sva_multiclock_strong_mixed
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
:expected_stdout: @sva_multiclock_strong_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) strong(a ##1 @(posedge d) b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110001010, 10'b0001011110, 10'b0111001100, 10'b0010111111, 10'b0110100001, 10'b0001101011,
      10'b0110000010, 10'b0010110110, 10'b0110101111, 10'b0100011011, 10'b0100010000, 10'b0111101010,
      10'b0001100100, 10'b0011001001, 10'b0110101010, 10'b0001100011, 10'b0010101010, 10'b0111000111,
      10'b0100110111, 10'b0011001101, 10'b0110010000, 10'b0111101011, 10'b0001110100, 10'b0101111001,
      10'b0110011000, 10'b0010101100, 10'b0011000111, 10'b0001011101, 10'b0010111100, 10'b0110110100,
      10'b0111010101, 10'b0101110010, 10'b0111000001, 10'b0010001011, 10'b0110100010, 10'b0011100000,
      10'b0010100111, 10'b0010111110, 10'b0001011101, 10'b0011110101, 10'b0110111101, 10'b0011101110,
      10'b0011000001, 10'b0100111100, 10'b0101000111, 10'b0100111100, 10'b0101110100, 10'b0001000111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
