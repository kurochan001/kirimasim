/*
:name: sva_multiclock_goto_mixed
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
:expected_stdout: @sva_multiclock_goto_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a[->2] ##1 @(posedge d) b[->1]) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111111111, 10'b0111001100, 10'b0011001101, 10'b0010010110, 10'b0011111100, 10'b0100011000,
      10'b0001100101, 10'b0111110011, 10'b0110100110, 10'b0110111010, 10'b0111001100, 10'b0001101111,
      10'b0100111010, 10'b0001111100, 10'b0010111010, 10'b0101011000, 10'b0010010010, 10'b0011111111,
      10'b0010101100, 10'b0111011100, 10'b0011111011, 10'b0110111101, 10'b0001001101, 10'b0110000010,
      10'b0110111100, 10'b0010010110, 10'b0010001101, 10'b0111111000, 10'b0010110000, 10'b0110100100,
      10'b0110001010, 10'b0111010100, 10'b0011110100, 10'b0100110110, 10'b0100110011, 10'b0011100011,
      10'b0111111100, 10'b0010111011, 10'b0001110110, 10'b0101000110, 10'b0011110111, 10'b0100000010,
      10'b0100001010, 10'b0011010100, 10'b0010010011, 10'b0111101010, 10'b0111011111, 10'b0010110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
