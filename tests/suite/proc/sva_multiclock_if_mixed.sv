/*
:name: sva_multiclock_if_mixed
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
:expected_stdout: @sva_multiclock_if_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) if (a) @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110100100, 10'b0001001101, 10'b0110101100, 10'b0100111110, 10'b0110110011, 10'b0011111010,
      10'b0100000001, 10'b0111110111, 10'b0111001101, 10'b0010111101, 10'b0111111111, 10'b0110011010,
      10'b0001001111, 10'b0011101001, 10'b0011010011, 10'b0001001010, 10'b0101010000, 10'b0011001110,
      10'b0101010111, 10'b0111011101, 10'b0011101111, 10'b0100111011, 10'b0011000110, 10'b0001011100,
      10'b0001100110, 10'b0010101111, 10'b0011111111, 10'b0100011100, 10'b0111000101, 10'b0111000100,
      10'b0100101100, 10'b0010011111, 10'b0011101011, 10'b0111111111, 10'b0010101001, 10'b0110110101,
      10'b0001100011, 10'b0101110110, 10'b0101101000, 10'b0110011101, 10'b0001111100, 10'b0100010000,
      10'b0010001010, 10'b0111111100, 10'b0101101011, 10'b0100111010, 10'b0101000100, 10'b0101010000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
