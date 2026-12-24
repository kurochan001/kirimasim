/*
:name: sva_multiclock_disable_flow_next_apart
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
:expected_stdout: @sva_multiclock_disable_flow_next_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) a ##1 @(posedge d) b |=> x ##1 y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100011000, 10'b0010111111, 10'b0100101000, 10'b0001111011, 10'b0100110111, 10'b0010000100,
      10'b0010011111, 10'b0010111111, 10'b1010110000, 10'b0010001010, 10'b0100111110, 10'b0010001010,
      10'b0001111110, 10'b0010100010, 10'b0100011001, 10'b1100011101, 10'b0010110100, 10'b0100011010,
      10'b0010111111, 10'b0010001101, 10'b0010111100, 10'b0001111101, 10'b0100010101, 10'b0010101111,
      10'b0010011111, 10'b0010110010, 10'b0100110010, 10'b0010111100, 10'b0100101001, 10'b1100111001,
      10'b0010111011, 10'b0010000100, 10'b1010101110, 10'b0001011101, 10'b0100110111, 10'b0100111011,
      10'b0100000000, 10'b0010111111, 10'b0100110010, 10'b0100010100, 10'b0010010110, 10'b0001001100,
      10'b0001110001, 10'b0010001111, 10'b0010110101, 10'b0100001100, 10'b0001011011, 10'b0010011111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
