/*
:name: sva_multiclock_concat_mixed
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
:expected_stdout: @sva_multiclock_concat_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##1 @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011001101, 10'b0101001110, 10'b0001011110, 10'b0110001110, 10'b0011101100, 10'b0010111110,
      10'b0010111111, 10'b0101001010, 10'b0010011110, 10'b0100111001, 10'b0101001100, 10'b0010000100,
      10'b0001100111, 10'b0111111101, 10'b0100100100, 10'b0101011001, 10'b0110011000, 10'b0011110100,
      10'b0100011111, 10'b0111001100, 10'b0100010011, 10'b0001111011, 10'b0100101111, 10'b0101001100,
      10'b0101010000, 10'b0100010100, 10'b0011111101, 10'b0010011111, 10'b0011010111, 10'b0001101111,
      10'b0111011011, 10'b0111011011, 10'b0111101100, 10'b0111001000, 10'b0110110010, 10'b0110111111,
      10'b0111000011, 10'b0100000011, 10'b0110001110, 10'b0101100101, 10'b0010101111, 10'b0011101011,
      10'b0101111101, 10'b0100110111, 10'b0110101011, 10'b0001011011, 10'b0001111100, 10'b0010001100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
