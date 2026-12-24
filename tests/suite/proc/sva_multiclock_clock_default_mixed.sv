/*
:name: sva_multiclock_clock_default_mixed
:description: a leading clock from the default clocking, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clock_default_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  default clocking cc @(posedge c); endclocking
  assert property (a ##1 @(posedge d) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111101011, 10'b0011111110, 10'b0010011000, 10'b0111110111, 10'b0110111101, 10'b0010000000,
      10'b0010101111, 10'b0011111100, 10'b0011100000, 10'b0011000111, 10'b0111110110, 10'b0110011100,
      10'b0111011011, 10'b0101101011, 10'b0001011001, 10'b0001001001, 10'b0100111100, 10'b0010001000,
      10'b0100001010, 10'b0111111111, 10'b0101111100, 10'b0001010011, 10'b0011010011, 10'b0011010111,
      10'b0011001010, 10'b0001000011, 10'b0101100110, 10'b0011001100, 10'b0111011000, 10'b0111101001,
      10'b0111011111, 10'b0010010010, 10'b0001101010, 10'b0111111000, 10'b0010101110, 10'b0100001001,
      10'b0010110110, 10'b0111101011, 10'b0100010100, 10'b0001111100, 10'b0111111101, 10'b0011100010,
      10'b0101111110, 10'b0101011101, 10'b0100101111, 10'b0101111101, 10'b0011000110, 10'b0111100010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
