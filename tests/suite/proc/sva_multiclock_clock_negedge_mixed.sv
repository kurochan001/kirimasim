/*
:name: sva_multiclock_clock_negedge_mixed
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
:expected_stdout: @sva_multiclock_clock_negedge_mixed.expected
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
      10'b0011100001, 10'b0110010110, 10'b0111010110, 10'b0110111010, 10'b0011111000, 10'b0100111110,
      10'b0110011001, 10'b0101110001, 10'b0110101110, 10'b0110100111, 10'b0100100110, 10'b0110111000,
      10'b0101101011, 10'b0010000101, 10'b0111110111, 10'b0111110100, 10'b0100110001, 10'b0001100100,
      10'b0011001001, 10'b0100000101, 10'b0001101000, 10'b0110101010, 10'b0011110000, 10'b0110110110,
      10'b0101100101, 10'b0101101010, 10'b0001111101, 10'b0100111010, 10'b0110111011, 10'b0011111101,
      10'b0010011101, 10'b0010001111, 10'b0010000010, 10'b0100101000, 10'b0010111110, 10'b0111101100,
      10'b0001110100, 10'b0100111111, 10'b0110011010, 10'b0100110000, 10'b0010111111, 10'b0011111001,
      10'b0001101110, 10'b0100110010, 10'b0110011100, 10'b0011001100, 10'b0111111110, 10'b0100010010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
