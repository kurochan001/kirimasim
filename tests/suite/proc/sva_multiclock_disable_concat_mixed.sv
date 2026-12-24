/*
:name: sva_multiclock_disable_concat_mixed
:description: a disable condition of a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_disable_concat_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) a ##1 @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001111000, 10'b0011101111, 10'b0001111100, 10'b0010111101, 10'b0001100011, 10'b0001001110,
      10'b0101010111, 10'b0010011100, 10'b0011110111, 10'b0100011110, 10'b0101101101, 10'b0111111001,
      10'b0101010011, 10'b0111011100, 10'b1110001000, 10'b0100111101, 10'b1010011100, 10'b1011101101,
      10'b0110110110, 10'b0111010100, 10'b0100011010, 10'b0101110100, 10'b0111110110, 10'b0001110011,
      10'b0101111110, 10'b0001111010, 10'b0011001011, 10'b0001000010, 10'b0101011011, 10'b0100111101,
      10'b0001111111, 10'b0001101101, 10'b0010011000, 10'b0011000101, 10'b0101111010, 10'b1001010010,
      10'b0001000001, 10'b0011111010, 10'b0101101111, 10'b0110100000, 10'b0100111011, 10'b0100010101,
      10'b0001011101, 10'b0001100111, 10'b0011011100, 10'b0110101110, 10'b0011011011, 10'b0001110111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
