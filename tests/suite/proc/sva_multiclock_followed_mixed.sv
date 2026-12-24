/*
:name: sva_multiclock_followed_mixed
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
:expected_stdout: @sva_multiclock_followed_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a #-# @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010110011, 10'b0111000111, 10'b0101001000, 10'b0110111011, 10'b0001111101, 10'b0101101101,
      10'b0111011101, 10'b0111101110, 10'b0100111101, 10'b0101001000, 10'b0111011011, 10'b0010011110,
      10'b0101101000, 10'b0110000111, 10'b0111101101, 10'b0010110100, 10'b0011110101, 10'b0010111111,
      10'b0011111001, 10'b0010110110, 10'b0011101100, 10'b0001110101, 10'b0111101010, 10'b0100101000,
      10'b0100100111, 10'b0110100110, 10'b0001011100, 10'b0100011011, 10'b0111111100, 10'b0101101101,
      10'b0101110110, 10'b0100100110, 10'b0001011011, 10'b0110111111, 10'b0111000100, 10'b0101010111,
      10'b0011000010, 10'b0111101001, 10'b0010010010, 10'b0011111100, 10'b0010101110, 10'b0011111110,
      10'b0110011000, 10'b0110111100, 10'b0110100110, 10'b0101011101, 10'b0010001000, 10'b0101110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
