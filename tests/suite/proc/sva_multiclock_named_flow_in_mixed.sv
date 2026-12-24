/*
:name: sva_multiclock_named_flow_in_mixed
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
:expected_stdout: @sva_multiclock_named_flow_in_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence s; b ##1 x; endsequence
  assert property (@(posedge c) a ##1 @(posedge d) s ##1 y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100100100, 10'b0111111101, 10'b0010101110, 10'b0010110011, 10'b0110111110, 10'b0011101100,
      10'b0111111110, 10'b0100110001, 10'b0110110101, 10'b0110001111, 10'b0110111101, 10'b0111101010,
      10'b0010001110, 10'b0111010101, 10'b0001111101, 10'b0010100001, 10'b0010111100, 10'b0100011100,
      10'b0100101001, 10'b0111110101, 10'b0111101111, 10'b0111101001, 10'b0110010100, 10'b0101011001,
      10'b0101111111, 10'b0111110111, 10'b0101110100, 10'b0010101100, 10'b0101100111, 10'b0011011010,
      10'b0001111010, 10'b0111010111, 10'b0011011111, 10'b0110100011, 10'b0111011111, 10'b0010101110,
      10'b0001000000, 10'b0101000011, 10'b0001111100, 10'b0111010010, 10'b0100011101, 10'b0100001100,
      10'b0001100000, 10'b0011000110, 10'b0001010111, 10'b0001001111, 10'b0010001000, 10'b0001110011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
