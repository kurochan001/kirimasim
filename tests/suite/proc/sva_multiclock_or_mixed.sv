/*
:name: sva_multiclock_or_mixed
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
:expected_stdout: @sva_multiclock_or_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a ##1 @(posedge d) b) or (x ##1 y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0101101010, 10'b0101100101, 10'b0001101001, 10'b0101011100, 10'b0010010101, 10'b0011110010,
      10'b0110001111, 10'b0001111011, 10'b0110111100, 10'b0010110101, 10'b0100101101, 10'b0100111000,
      10'b0100101000, 10'b0011111100, 10'b0101011111, 10'b0010001000, 10'b0110011000, 10'b0100110100,
      10'b0011111010, 10'b0110111000, 10'b0110111001, 10'b0010111101, 10'b0111111111, 10'b0111111101,
      10'b0100010001, 10'b0111111001, 10'b0101111111, 10'b0001101000, 10'b0011101011, 10'b0101010001,
      10'b0011111101, 10'b0011111001, 10'b0100101101, 10'b0010111001, 10'b0101111000, 10'b0010010001,
      10'b0101101111, 10'b0101101111, 10'b0100101001, 10'b0011000101, 10'b0100110110, 10'b0010011011,
      10'b0001111111, 10'b0001000000, 10'b0100100010, 10'b0111011110, 10'b0101011001, 10'b0100110101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
