/*
:name: sva_multiclock_clock_negedge_apart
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
:expected_stdout: @sva_multiclock_clock_negedge_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  wire dn = !d;
  assert property (@(posedge c) a ##1 @(negedge dn) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100010100, 10'b0001110100, 10'b0100111110, 10'b0100100100, 10'b0001110101, 10'b0100100100,
      10'b0100110011, 10'b0001111111, 10'b0100010010, 10'b0100110000, 10'b0001110110, 10'b0010101101,
      10'b0001100101, 10'b0001000100, 10'b0010111110, 10'b0100110011, 10'b0100011000, 10'b0100111100,
      10'b0010111101, 10'b0010110000, 10'b0010110101, 10'b0100100001, 10'b0010101010, 10'b0010111001,
      10'b0100100011, 10'b0001110111, 10'b0100001001, 10'b0100101110, 10'b0100011100, 10'b0100001001,
      10'b0010111101, 10'b0010000011, 10'b0100010000, 10'b0100011000, 10'b0010000111, 10'b0100000110,
      10'b0010001010, 10'b0010111100, 10'b0100101010, 10'b0100111110, 10'b0010001101, 10'b0010010011,
      10'b0100010100, 10'b0100110100, 10'b0100111100, 10'b0100111111, 10'b0010110011, 10'b0001011001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
