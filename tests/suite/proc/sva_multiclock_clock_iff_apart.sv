/*
:name: sva_multiclock_clock_iff_apart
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
:expected_stdout: @sva_multiclock_clock_iff_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##1 @(posedge any iff gate) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001110000, 10'b0001110100, 10'b0010001100, 10'b0100100011, 10'b0001110111, 10'b0010111011,
      10'b0010110100, 10'b0100010010, 10'b0010011000, 10'b0100111101, 10'b0100001001, 10'b0001011000,
      10'b0001101010, 10'b0100001101, 10'b0001111010, 10'b0100100011, 10'b0100111100, 10'b0010111000,
      10'b0100101011, 10'b0100010101, 10'b0100001101, 10'b0100100001, 10'b0100101100, 10'b0010111101,
      10'b0010001111, 10'b0010111000, 10'b0001110010, 10'b0010001110, 10'b0010101110, 10'b0010010111,
      10'b0100000011, 10'b0100000101, 10'b0010011110, 10'b0010111101, 10'b0010110100, 10'b0100111001,
      10'b0010011110, 10'b0010100000, 10'b0010110001, 10'b0010000000, 10'b0010010010, 10'b0010011010,
      10'b0100001110, 10'b0010111000, 10'b0100101110, 10'b0010011010, 10'b0100111101, 10'b0010111111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
