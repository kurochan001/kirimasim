/*
:name: sva_multiclock_and_first_mixed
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
:expected_stdout: @sva_multiclock_and_first_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a and (b ##1 x)) ##1 @(posedge d) y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011100111, 10'b0110110000, 10'b0011101101, 10'b0111101000, 10'b0100110111, 10'b0011011010,
      10'b0111000110, 10'b0110111101, 10'b0111101001, 10'b0001001010, 10'b0001111110, 10'b0011000001,
      10'b0111100100, 10'b0011111010, 10'b0010110110, 10'b0001101100, 10'b0111111101, 10'b0010000101,
      10'b0110110100, 10'b0100100010, 10'b0100011111, 10'b0101001011, 10'b0100010000, 10'b0011100001,
      10'b0001101111, 10'b0111100000, 10'b0111001111, 10'b0110111001, 10'b0010110111, 10'b0001001100,
      10'b0001001101, 10'b0111100001, 10'b0100111100, 10'b0010000001, 10'b0101101010, 10'b0011110100,
      10'b0100011101, 10'b0100111100, 10'b0110001110, 10'b0100001111, 10'b0111000010, 10'b0010001111,
      10'b0111001111, 10'b0100001111, 10'b0100000011, 10'b0101110010, 10'b0010101110, 10'b0100101110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
