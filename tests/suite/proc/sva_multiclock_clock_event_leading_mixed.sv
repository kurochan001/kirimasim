/*
:name: sva_multiclock_clock_event_leading_mixed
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
:expected_stdout: @sva_multiclock_clock_event_leading_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  event ev;
  always @(posedge d) -> ev;
  assert property (@(ev) a ##1 @(posedge c) b |=> @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100111101, 10'b0011001111, 10'b0100010101, 10'b0101001011, 10'b0101110010, 10'b0011100101,
      10'b0100011010, 10'b0111001111, 10'b0100010100, 10'b0110000101, 10'b0110111100, 10'b0011101001,
      10'b0100001111, 10'b0111011110, 10'b0111111010, 10'b0101100000, 10'b0110111110, 10'b0001001001,
      10'b0011110001, 10'b0100010110, 10'b0110110111, 10'b0110110010, 10'b0101101101, 10'b0001000000,
      10'b0111111100, 10'b0011011111, 10'b0010101111, 10'b0110111000, 10'b0001011111, 10'b0011001111,
      10'b0111001110, 10'b0110111010, 10'b0111001100, 10'b0101101101, 10'b0110100101, 10'b0011111001,
      10'b0110110001, 10'b0111000010, 10'b0111111000, 10'b0110011101, 10'b0101001001, 10'b0110101111,
      10'b0001110010, 10'b0001010110, 10'b0111100101, 10'b0100110101, 10'b0001101111, 10'b0110101100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
