/*
:name: sva_multiclock_clock_global_mixed
:description: one form of the second clock, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clock_global_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  global clocking @(posedge d); endclocking
  assert property (@(posedge c) a ##1 @($global_clock) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100101110, 10'b0111001101, 10'b0101011110, 10'b0010101111, 10'b0111110001, 10'b0010111000,
      10'b0011111000, 10'b0011101100, 10'b0101001010, 10'b0110111010, 10'b0110010100, 10'b0100101111,
      10'b0011011101, 10'b0001111011, 10'b0111010110, 10'b0111011010, 10'b0100111011, 10'b0111111100,
      10'b0011111101, 10'b0111010101, 10'b0001110111, 10'b0011001001, 10'b0100111000, 10'b0011110111,
      10'b0111010101, 10'b0100110110, 10'b0011000111, 10'b0010110011, 10'b0111101110, 10'b0010010110,
      10'b0010101110, 10'b0111100111, 10'b0101011010, 10'b0010111100, 10'b0111101011, 10'b0111001001,
      10'b0100011110, 10'b0001011001, 10'b0101101001, 10'b0010110101, 10'b0100101101, 10'b0110100001,
      10'b0110100111, 10'b0101110100, 10'b0101111100, 10'b0111010110, 10'b0011000001, 10'b0100110010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
