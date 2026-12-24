/*
:name: sva_multiclock_iff_mixed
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
:expected_stdout: @sva_multiclock_iff_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a |=> @(posedge d) b) iff (x ##1 y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0101100110, 10'b0001110010, 10'b0110000110, 10'b0001100101, 10'b0101111110, 10'b0011011010,
      10'b0001011111, 10'b0010011011, 10'b0100101001, 10'b0111111011, 10'b0110110001, 10'b0101111011,
      10'b0101111001, 10'b0111110100, 10'b0110100001, 10'b0100100110, 10'b0010000110, 10'b0001110111,
      10'b0010011000, 10'b0010001010, 10'b0100110010, 10'b0011001001, 10'b0101111001, 10'b0010101101,
      10'b0110000100, 10'b0001110101, 10'b0101011110, 10'b0011110011, 10'b0100001111, 10'b0100101110,
      10'b0110010100, 10'b0100110010, 10'b0001000001, 10'b0111001110, 10'b0101011100, 10'b0101100111,
      10'b0111110111, 10'b0100110011, 10'b0111111001, 10'b0100111100, 10'b0010010110, 10'b0101110001,
      10'b0110010011, 10'b0010100111, 10'b0100111101, 10'b0010111010, 10'b0111110111, 10'b0001111010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
