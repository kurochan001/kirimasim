/*
:name: sva_multiclock_named_clocked_mixed
:description: clocks through named sequences and properties, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_named_clocked_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sd; @(posedge d) b ##1 x; endsequence
  assert property (@(posedge c) a |=> sd) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010110001, 10'b0110111100, 10'b0111011100, 10'b0101101110, 10'b0010111101, 10'b0001111011,
      10'b0110110011, 10'b0111110001, 10'b0111111100, 10'b0111011000, 10'b0010100100, 10'b0011110010,
      10'b0011111111, 10'b0110010010, 10'b0111000100, 10'b0010100101, 10'b0110110101, 10'b0100010110,
      10'b0101010110, 10'b0101001100, 10'b0011111000, 10'b0010110000, 10'b0101111110, 10'b0011001000,
      10'b0011110100, 10'b0101111100, 10'b0010111010, 10'b0101101110, 10'b0011100100, 10'b0110100011,
      10'b0010001101, 10'b0111110100, 10'b0011110101, 10'b0110101110, 10'b0110010100, 10'b0001101001,
      10'b0111010110, 10'b0111000010, 10'b0111011010, 10'b0100101100, 10'b0111111001, 10'b0001111010,
      10'b0010101101, 10'b0011101101, 10'b0101101111, 10'b0101111001, 10'b0101101101, 10'b0001010111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
