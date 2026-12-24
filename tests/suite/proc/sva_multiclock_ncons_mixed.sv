/*
:name: sva_multiclock_ncons_mixed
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
:expected_stdout: @sva_multiclock_ncons_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a[=1] ##1 @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111000100, 10'b0100101100, 10'b0111110101, 10'b0010111111, 10'b0110110001, 10'b0111101000,
      10'b0110010011, 10'b0101001111, 10'b0001110100, 10'b0110100111, 10'b0011011001, 10'b0010001101,
      10'b0110101111, 10'b0100111110, 10'b0011011010, 10'b0011101100, 10'b0001110101, 10'b0111110010,
      10'b0010111110, 10'b0101011101, 10'b0100100101, 10'b0001110001, 10'b0011110001, 10'b0100100101,
      10'b0011100111, 10'b0011000000, 10'b0010111101, 10'b0001001110, 10'b0011010011, 10'b0101111010,
      10'b0111001001, 10'b0110101001, 10'b0100110101, 10'b0100111001, 10'b0011110001, 10'b0110110100,
      10'b0010100110, 10'b0001111000, 10'b0110011101, 10'b0100111000, 10'b0111111101, 10'b0010110110,
      10'b0011110001, 10'b0101000100, 10'b0100011111, 10'b0111011101, 10'b0110000111, 10'b0011111111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
