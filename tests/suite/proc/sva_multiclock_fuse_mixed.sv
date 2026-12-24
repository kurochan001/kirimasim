/*
:name: sva_multiclock_fuse_mixed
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
:expected_stdout: @sva_multiclock_fuse_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##0 @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011011111, 10'b0110010101, 10'b0001111101, 10'b0001101000, 10'b0100010011, 10'b0010111100,
      10'b0001111001, 10'b0010100101, 10'b0111111001, 10'b0001101101, 10'b0001111010, 10'b0001110001,
      10'b0011101111, 10'b0010001110, 10'b0110110111, 10'b0100111111, 10'b0101110001, 10'b0110000000,
      10'b0111110101, 10'b0001110111, 10'b0010111010, 10'b0110111010, 10'b0101011100, 10'b0100111010,
      10'b0010111100, 10'b0010101111, 10'b0111010110, 10'b0110110011, 10'b0101011010, 10'b0001101001,
      10'b0001001111, 10'b0111000001, 10'b0010111101, 10'b0100110101, 10'b0011111101, 10'b0101101100,
      10'b0100101111, 10'b0100000110, 10'b0101010100, 10'b0010110111, 10'b0001111101, 10'b0110110110,
      10'b0110000001, 10'b0011110010, 10'b0111011000, 10'b0011010000, 10'b0110100111, 10'b0100101010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
