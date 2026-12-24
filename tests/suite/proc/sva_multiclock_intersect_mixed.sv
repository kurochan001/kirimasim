/*
:name: sva_multiclock_intersect_mixed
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
:expected_stdout: @sva_multiclock_intersect_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) ((a ##[1:2] b) intersect (x ##[1:2] y)) ##1 @(posedge d) a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111001101, 10'b0100010101, 10'b0111100110, 10'b0111101101, 10'b0010110100, 10'b0010111100,
      10'b0110010101, 10'b0100110001, 10'b0110111100, 10'b0010011011, 10'b0100100101, 10'b0111111110,
      10'b0110111011, 10'b0001111111, 10'b0111101001, 10'b0100011101, 10'b0111010100, 10'b0010101011,
      10'b0010001001, 10'b0010110101, 10'b0010010100, 10'b0110111111, 10'b0110111101, 10'b0011011100,
      10'b0110101101, 10'b0100000110, 10'b0001111010, 10'b0111001010, 10'b0010001111, 10'b0101111001,
      10'b0010110001, 10'b0101011000, 10'b0010110101, 10'b0001100100, 10'b0001101100, 10'b0001101000,
      10'b0100000101, 10'b0001101111, 10'b0010101110, 10'b0111101111, 10'b0011010110, 10'b0001011111,
      10'b0010011111, 10'b0010110101, 10'b0101010010, 10'b0110101010, 10'b0010011010, 10'b0001110101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
