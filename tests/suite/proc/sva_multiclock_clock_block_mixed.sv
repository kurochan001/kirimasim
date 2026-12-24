/*
:name: sva_multiclock_clock_block_mixed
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
:expected_stdout: @sva_multiclock_clock_block_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  clocking cb @(posedge d); input b; endclocking
  assert property (@(posedge c) a ##1 @(cb) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001011001, 10'b0011011101, 10'b0101111111, 10'b0011011111, 10'b0111100111, 10'b0001110101,
      10'b0110101111, 10'b0010101110, 10'b0110111001, 10'b0001111000, 10'b0011101110, 10'b0110111111,
      10'b0101011011, 10'b0011100100, 10'b0100011010, 10'b0111010100, 10'b0101110101, 10'b0110111111,
      10'b0010011100, 10'b0101111101, 10'b0110011101, 10'b0010011001, 10'b0111001011, 10'b0100000100,
      10'b0100000101, 10'b0010111100, 10'b0101000001, 10'b0110110001, 10'b0001110100, 10'b0010111011,
      10'b0001111000, 10'b0110001100, 10'b0110001111, 10'b0110100001, 10'b0111001111, 10'b0001011010,
      10'b0111010100, 10'b0001011100, 10'b0010000100, 10'b0011000010, 10'b0110100110, 10'b0011001101,
      10'b0010111101, 10'b0100010111, 10'b0110110001, 10'b0001010000, 10'b0100011001, 10'b0101011000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
