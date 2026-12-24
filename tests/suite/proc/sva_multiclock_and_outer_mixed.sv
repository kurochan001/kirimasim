/*
:name: sva_multiclock_and_outer_mixed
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
:expected_stdout: @sva_multiclock_and_outer_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) (x and (@(posedge c) y ##1 b))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100111111, 10'b0100111001, 10'b0001001101, 10'b0110101100, 10'b0111110101, 10'b0111111101,
      10'b0100010110, 10'b0101011101, 10'b0010010010, 10'b0111001101, 10'b0100011001, 10'b0100100101,
      10'b0010111011, 10'b0110111101, 10'b0110100001, 10'b0011111000, 10'b0100110110, 10'b0100010111,
      10'b0011011111, 10'b0111111100, 10'b0001110100, 10'b0111110011, 10'b0100110101, 10'b0110111110,
      10'b0010011011, 10'b0111110111, 10'b0111000110, 10'b0010001111, 10'b0101010100, 10'b0001111010,
      10'b0100000001, 10'b0011010100, 10'b0111111100, 10'b0111111100, 10'b0001010111, 10'b0111101100,
      10'b0010110111, 10'b0011011110, 10'b0111101111, 10'b0010111101, 10'b0111001001, 10'b0011110101,
      10'b0101011101, 10'b0110100010, 10'b0100011010, 10'b0010100000, 10'b0110011110, 10'b0010001000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
