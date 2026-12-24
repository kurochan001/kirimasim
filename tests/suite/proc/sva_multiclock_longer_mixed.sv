/*
:name: sva_multiclock_longer_mixed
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
:expected_stdout: @sva_multiclock_longer_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##[1:2] b ##1 @(posedge d) x[*2] ##1 y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011011111, 10'b0010110110, 10'b0111011100, 10'b0001010101, 10'b0011111110, 10'b0110110010,
      10'b0011010100, 10'b0111110111, 10'b0001000110, 10'b0101100111, 10'b0111110000, 10'b0011101100,
      10'b0011010111, 10'b0001110011, 10'b0100110111, 10'b0110110100, 10'b0111101111, 10'b0100101101,
      10'b0101010010, 10'b0110101001, 10'b0100111111, 10'b0110111000, 10'b0001100110, 10'b0010000100,
      10'b0001100101, 10'b0101110010, 10'b0010101011, 10'b0001011010, 10'b0111111100, 10'b0100111101,
      10'b0010011100, 10'b0101001100, 10'b0111111110, 10'b0100111000, 10'b0011111001, 10'b0110111010,
      10'b0010101101, 10'b0011111011, 10'b0010010100, 10'b0010101001, 10'b0110000101, 10'b0001000101,
      10'b0011010111, 10'b0001111111, 10'b0011111001, 10'b0011110111, 10'b0011110111, 10'b0111110111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
