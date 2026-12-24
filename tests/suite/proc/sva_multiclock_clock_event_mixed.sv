/*
:name: sva_multiclock_clock_event_mixed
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
:expected_stdout: @sva_multiclock_clock_event_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  event ev;
  always @(posedge d) -> ev;
  assert property (@(posedge c) a ##1 @(ev) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001111101, 10'b0001111000, 10'b0110111100, 10'b0011000000, 10'b0101101001, 10'b0110011000,
      10'b0110110111, 10'b0100010110, 10'b0110000100, 10'b0001110111, 10'b0110101100, 10'b0110100011,
      10'b0001010000, 10'b0010111000, 10'b0011111101, 10'b0110110011, 10'b0011101111, 10'b0100111000,
      10'b0111101110, 10'b0111010010, 10'b0010001110, 10'b0111111010, 10'b0001001111, 10'b0100010001,
      10'b0001100100, 10'b0110011100, 10'b0111111001, 10'b0011010101, 10'b0100011010, 10'b0001111100,
      10'b0101100010, 10'b0110101110, 10'b0111000001, 10'b0011010110, 10'b0101101110, 10'b0110011010,
      10'b0101001010, 10'b0110111100, 10'b0100011111, 10'b0110100011, 10'b0110010011, 10'b0100101001,
      10'b0111010100, 10'b0101101110, 10'b0010000000, 10'b0100111001, 10'b0010101011, 10'b0110100111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
