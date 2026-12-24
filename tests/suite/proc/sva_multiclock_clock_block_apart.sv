/*
:name: sva_multiclock_clock_block_apart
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
:expected_stdout: @sva_multiclock_clock_block_apart.expected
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
      10'b0001000011, 10'b0100001101, 10'b0001010001, 10'b0010110101, 10'b0010110100, 10'b0001011010,
      10'b0100010001, 10'b0100101101, 10'b0001100110, 10'b0010001110, 10'b0010011100, 10'b0010010101,
      10'b0001010110, 10'b0100101101, 10'b0100100001, 10'b0100110101, 10'b0100111100, 10'b0010111100,
      10'b0010111111, 10'b0001001100, 10'b0010001110, 10'b0010101011, 10'b0100001111, 10'b0100011111,
      10'b0010001001, 10'b0001011100, 10'b0010111000, 10'b0100111111, 10'b0100110110, 10'b0001010000,
      10'b0001010010, 10'b0100110000, 10'b0010010101, 10'b0010010101, 10'b0010111001, 10'b0010111111,
      10'b0010111011, 10'b0010111100, 10'b0001111101, 10'b0100101101, 10'b0010101000, 10'b0001100001,
      10'b0100111100, 10'b0100000010, 10'b0010011100, 10'b0100110110, 10'b0100101111, 10'b0010101100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
