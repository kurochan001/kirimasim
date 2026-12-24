/*
:name: sva_multiclock_clock_event_apart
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
:expected_stdout: @sva_multiclock_clock_event_apart.expected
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
      10'b0010110011, 10'b0100100111, 10'b0010011100, 10'b0100010100, 10'b0001101111, 10'b0010010001,
      10'b0001110111, 10'b0010110011, 10'b0100011101, 10'b0100111100, 10'b0100010101, 10'b0001011011,
      10'b0100111010, 10'b0100011100, 10'b0010001110, 10'b0100110100, 10'b0100110110, 10'b0010000001,
      10'b0001111011, 10'b0010000110, 10'b0010011111, 10'b0100001010, 10'b0100001100, 10'b0100111000,
      10'b0100110100, 10'b0010000110, 10'b0010111100, 10'b0010010110, 10'b0001110011, 10'b0001111111,
      10'b0010011100, 10'b0010101101, 10'b0010011111, 10'b0100011010, 10'b0100100101, 10'b0010111110,
      10'b0010010111, 10'b0100011100, 10'b0100110000, 10'b0100001110, 10'b0100011000, 10'b0100010111,
      10'b0010110001, 10'b0100101111, 10'b0001101101, 10'b0001010001, 10'b0001101011, 10'b0001010010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
