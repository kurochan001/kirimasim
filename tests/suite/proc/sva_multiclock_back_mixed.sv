/*
:name: sva_multiclock_back_mixed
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
:expected_stdout: @sva_multiclock_back_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##0 @(posedge d) b ##1 @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010101110, 10'b0001000000, 10'b0110100010, 10'b0001001010, 10'b0101100011, 10'b0100101100,
      10'b0110110000, 10'b0111101000, 10'b0100101110, 10'b0100010101, 10'b0111011110, 10'b0001100011,
      10'b0011011011, 10'b0100111010, 10'b0010100011, 10'b0111000110, 10'b0100111000, 10'b0001111111,
      10'b0111110010, 10'b0101110100, 10'b0101010111, 10'b0111111011, 10'b0100101011, 10'b0100101001,
      10'b0001100111, 10'b0111011000, 10'b0110101100, 10'b0111010110, 10'b0100101110, 10'b0101101010,
      10'b0101110100, 10'b0110000100, 10'b0001011000, 10'b0101010111, 10'b0100111111, 10'b0001000001,
      10'b0100000110, 10'b0111111011, 10'b0010100100, 10'b0101111000, 10'b0100110101, 10'b0101101110,
      10'b0100101101, 10'b0011011110, 10'b0010100011, 10'b0100110111, 10'b0010101100, 10'b0001011000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
