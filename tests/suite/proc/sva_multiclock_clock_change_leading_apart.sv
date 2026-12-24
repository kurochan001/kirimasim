/*
:name: sva_multiclock_clock_change_leading_apart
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
:expected_stdout: @sva_multiclock_clock_change_leading_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  bit dt;
  always @(posedge d) dt = !dt;
  assert property (@(dt) a ##1 @(posedge c) b |=> @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001111110, 10'b0010101011, 10'b0010100100, 10'b0001011100, 10'b0001100101, 10'b0100101010,
      10'b0001001011, 10'b0100001010, 10'b0001011110, 10'b0100000101, 10'b0100111011, 10'b0010100100,
      10'b0010111001, 10'b0010110011, 10'b0010111110, 10'b0010110100, 10'b0001110100, 10'b0010101100,
      10'b0100111010, 10'b0010101011, 10'b0100001001, 10'b0100110010, 10'b0010100101, 10'b0100101100,
      10'b0001111101, 10'b0100110100, 10'b0100011100, 10'b0100111000, 10'b0010111111, 10'b0100111100,
      10'b0010011100, 10'b0100011000, 10'b0010101110, 10'b0100111010, 10'b0100100110, 10'b0010010100,
      10'b0100111000, 10'b0100000100, 10'b0010111001, 10'b0010110111, 10'b0010011001, 10'b0100101110,
      10'b0100001100, 10'b0010100111, 10'b0100001000, 10'b0100011111, 10'b0001101000, 10'b0100011010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
