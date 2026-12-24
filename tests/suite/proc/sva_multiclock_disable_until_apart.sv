/*
:name: sva_multiclock_disable_until_apart
:description: a disable condition of a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_disable_until_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) (a |=> @(posedge d) b) until (x ##1 y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010010000, 10'b0100110010, 10'b0010111111, 10'b0010110001, 10'b0100111111, 10'b0100011101,
      10'b0010100001, 10'b0100010000, 10'b0100000011, 10'b0001101001, 10'b0100101100, 10'b0010101101,
      10'b0010101011, 10'b0100001101, 10'b0100111110, 10'b0010110010, 10'b0100111110, 10'b1100011001,
      10'b0010101001, 10'b0001111100, 10'b0010100010, 10'b0100011101, 10'b0010101111, 10'b0001111111,
      10'b0001000110, 10'b0100101110, 10'b0100011010, 10'b1010001000, 10'b0100011011, 10'b0001011101,
      10'b0100110110, 10'b0001000100, 10'b0100011111, 10'b1100010110, 10'b0100110101, 10'b0010100010,
      10'b1001100100, 10'b0100001011, 10'b0010000000, 10'b0010011101, 10'b0100011100, 10'b0010011100,
      10'b0100000101, 10'b0100101011, 10'b0010010000, 10'b0001110111, 10'b0001111101, 10'b0010000000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
