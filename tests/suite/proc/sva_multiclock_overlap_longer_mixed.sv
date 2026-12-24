/*
:name: sva_multiclock_overlap_longer_mixed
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
:expected_stdout: @sva_multiclock_overlap_longer_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##1 b |-> @(posedge d) x ##1 y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110110101, 10'b0001111000, 10'b0001100111, 10'b0001111101, 10'b0110000111, 10'b0010101100,
      10'b0011101110, 10'b0110110001, 10'b0001110100, 10'b0010101010, 10'b0110111011, 10'b0100000110,
      10'b0010100000, 10'b0011111010, 10'b0010100111, 10'b0100111010, 10'b0100111110, 10'b0101100001,
      10'b0100110111, 10'b0010111101, 10'b0110011100, 10'b0111101010, 10'b0111001101, 10'b0001000110,
      10'b0010100011, 10'b0100101111, 10'b0010011111, 10'b0111011101, 10'b0100100001, 10'b0011101110,
      10'b0100011111, 10'b0110111110, 10'b0101110000, 10'b0010110111, 10'b0010111101, 10'b0111110101,
      10'b0111010010, 10'b0100101110, 10'b0010011110, 10'b0101110000, 10'b0011100101, 10'b0110000011,
      10'b0001010111, 10'b0111101111, 10'b0001011101, 10'b0011010100, 10'b0001010000, 10'b0101010011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
