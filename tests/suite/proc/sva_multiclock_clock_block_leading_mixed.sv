/*
:name: sva_multiclock_clock_block_leading_mixed
:description: one form of the leading clock, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clock_block_leading_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  clocking cb @(posedge d); input b; endclocking
  assert property (@(cb) a ##1 @(posedge c) b |=> @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100001011, 10'b0001001110, 10'b0101111111, 10'b0010101101, 10'b0111000111, 10'b0001010101,
      10'b0011110110, 10'b0010111100, 10'b0100110001, 10'b0111001111, 10'b0011111110, 10'b0011111111,
      10'b0010110010, 10'b0100000100, 10'b0100111101, 10'b0010011000, 10'b0100010001, 10'b0011110100,
      10'b0011101100, 10'b0100001010, 10'b0010100101, 10'b0101000101, 10'b0010011010, 10'b0001011011,
      10'b0101010111, 10'b0110111000, 10'b0110111011, 10'b0010111100, 10'b0001101100, 10'b0100001010,
      10'b0001010001, 10'b0001100111, 10'b0111010000, 10'b0101110001, 10'b0101110010, 10'b0011000110,
      10'b0010100010, 10'b0001011111, 10'b0010110101, 10'b0010101111, 10'b0010110111, 10'b0010000101,
      10'b0111100000, 10'b0001111010, 10'b0011000111, 10'b0100111111, 10'b0111110000, 10'b0101110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
