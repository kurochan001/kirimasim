/*
:name: sva_multiclock_sampled_past_two_mixed
:description: sampled value functions on the clocks that flow to them, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_sampled_past_two_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) $past(b, 2) ##1 @(posedge c) $past(b, 2)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111001111, 10'b0011001010, 10'b0001111011, 10'b0001101100, 10'b0110011110, 10'b0101100000,
      10'b0010100100, 10'b0100111111, 10'b0110101110, 10'b0100101101, 10'b0110010110, 10'b0100010111,
      10'b0101101101, 10'b0100001100, 10'b0010010000, 10'b0010001001, 10'b0101011101, 10'b0110110101,
      10'b0110000010, 10'b0111010111, 10'b0011001000, 10'b0100011000, 10'b0110110111, 10'b0010010110,
      10'b0101001100, 10'b0010011010, 10'b0110100111, 10'b0100110100, 10'b0100101111, 10'b0100101001,
      10'b0010001100, 10'b0100111101, 10'b0101010110, 10'b0101011100, 10'b0100101000, 10'b0100001000,
      10'b0001111100, 10'b0001001110, 10'b0011000000, 10'b0001100100, 10'b0111101111, 10'b0101001001,
      10'b0110011111, 10'b0010111110, 10'b0111000101, 10'b0100100110, 10'b0001010100, 10'b0100011101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
