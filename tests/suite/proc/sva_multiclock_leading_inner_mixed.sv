/*
:name: sva_multiclock_leading_inner_mixed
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
:expected_stdout: @sva_multiclock_leading_inner_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge e) (@(posedge c) a |=> b) and (@(posedge c) x |=> @(posedge d) y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010100100, 10'b0101011010, 10'b0110010111, 10'b0111011101, 10'b0001001000, 10'b0111111011,
      10'b0111101111, 10'b0010001110, 10'b0111111001, 10'b0011101001, 10'b0011111010, 10'b0111011101,
      10'b0101000111, 10'b0111110101, 10'b0010001110, 10'b0101011000, 10'b0011010100, 10'b0010011011,
      10'b0011101001, 10'b0001111111, 10'b0001101000, 10'b0111011011, 10'b0111011111, 10'b0011010011,
      10'b0100100101, 10'b0101001110, 10'b0111100101, 10'b0100000101, 10'b0111110110, 10'b0010010010,
      10'b0001111010, 10'b0101111001, 10'b0011001100, 10'b0110010001, 10'b0111010011, 10'b0011101000,
      10'b0011011101, 10'b0110110100, 10'b0101110000, 10'b0101110000, 10'b0011001110, 10'b0100101111,
      10'b0010111000, 10'b0001001100, 10'b0011100000, 10'b0011001010, 10'b0101111100, 10'b0110110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
