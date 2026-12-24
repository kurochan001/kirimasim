/*
:name: sva_multiclock_paren_mixed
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
:expected_stdout: @sva_multiclock_paren_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a ##1 @(posedge d) b) ##1 x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010011111, 10'b0010111101, 10'b0011101111, 10'b0100011010, 10'b0101011010, 10'b0010101110,
      10'b0010011101, 10'b0011101100, 10'b0111110001, 10'b0111010110, 10'b0011011011, 10'b0111000001,
      10'b0111110001, 10'b0111101011, 10'b0100101101, 10'b0111110001, 10'b0011111110, 10'b0111011001,
      10'b0100111000, 10'b0101110110, 10'b0010111000, 10'b0101101001, 10'b0011111010, 10'b0011100101,
      10'b0111000101, 10'b0001101010, 10'b0001100111, 10'b0101111010, 10'b0110011110, 10'b0001111101,
      10'b0111001000, 10'b0110011001, 10'b0111111110, 10'b0101101011, 10'b0011101100, 10'b0100101011,
      10'b0001011101, 10'b0100100111, 10'b0111011000, 10'b0100101100, 10'b0101101011, 10'b0101100110,
      10'b0010110011, 10'b0111111010, 10'b0111101111, 10'b0001111010, 10'b0010111100, 10'b0100111100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
