/*
:name: sva_multiclock_leading_delay_mixed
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
:expected_stdout: @sva_multiclock_leading_delay_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) ##1 a ##0 @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001000011, 10'b0010101001, 10'b0001110110, 10'b0100010111, 10'b0011111111, 10'b0101011111,
      10'b0100100101, 10'b0101100101, 10'b0100100101, 10'b0101110001, 10'b0101011101, 10'b0001100100,
      10'b0110111110, 10'b0100101101, 10'b0010011100, 10'b0111000010, 10'b0101001111, 10'b0111010001,
      10'b0001010011, 10'b0111010111, 10'b0001010000, 10'b0001100101, 10'b0011111110, 10'b0010011010,
      10'b0101111011, 10'b0010011111, 10'b0011111110, 10'b0010100001, 10'b0101001010, 10'b0001010111,
      10'b0101101100, 10'b0111011011, 10'b0001101001, 10'b0011101101, 10'b0101111110, 10'b0110101101,
      10'b0100001101, 10'b0111011111, 10'b0110111100, 10'b0110010100, 10'b0011101100, 10'b0010011100,
      10'b0110001101, 10'b0001010110, 10'b0010101110, 10'b0100101110, 10'b0001001100, 10'b0010001101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
