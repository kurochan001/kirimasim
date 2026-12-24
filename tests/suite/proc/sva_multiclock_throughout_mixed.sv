/*
:name: sva_multiclock_throughout_mixed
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
:expected_stdout: @sva_multiclock_throughout_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##1 @(posedge d) (b throughout (x ##[1:2] y))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010100010, 10'b0001100110, 10'b0111111101, 10'b0110110111, 10'b0001001011, 10'b0100111110,
      10'b0100000000, 10'b0101101000, 10'b0111110010, 10'b0001011110, 10'b0111100111, 10'b0010100010,
      10'b0110111100, 10'b0111110101, 10'b0011111101, 10'b0010000110, 10'b0101101001, 10'b0010001101,
      10'b0100001101, 10'b0100110011, 10'b0111110001, 10'b0011010100, 10'b0001100100, 10'b0010111111,
      10'b0111101111, 10'b0010111010, 10'b0110010100, 10'b0001001101, 10'b0100011101, 10'b0101101000,
      10'b0100001011, 10'b0111000000, 10'b0010111100, 10'b0101110010, 10'b0111110000, 10'b0100110011,
      10'b0111011000, 10'b0101011000, 10'b0101000110, 10'b0010010101, 10'b0011010101, 10'b0010011101,
      10'b0101011100, 10'b0110011010, 10'b0001111110, 10'b0110100011, 10'b0100111100, 10'b0001001101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
