/*
:name: sva_multiclock_disable_flow_next_mixed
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
:expected_stdout: @sva_multiclock_disable_flow_next_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) a ##1 @(posedge d) b |=> x ##1 y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010010000, 10'b0111110010, 10'b0001011101, 10'b0011011001, 10'b0111011100, 10'b0010010011,
      10'b0001010010, 10'b0110100101, 10'b0110111111, 10'b0010111111, 10'b1111000011, 10'b0011101100,
      10'b0100000100, 10'b0100001000, 10'b0110010100, 10'b1111110111, 10'b0010101011, 10'b0001110111,
      10'b0010001111, 10'b0011011100, 10'b0111100100, 10'b0101111101, 10'b1011001001, 10'b0101011010,
      10'b1110010010, 10'b0001011001, 10'b0001101000, 10'b0011000111, 10'b0111101011, 10'b0111111110,
      10'b0010111011, 10'b0100010110, 10'b0101101010, 10'b0110011100, 10'b0011001110, 10'b0010001101,
      10'b0011111001, 10'b0101110010, 10'b0001010110, 10'b0110111000, 10'b0110110001, 10'b0010000100,
      10'b0011111010, 10'b0010111110, 10'b0100001010, 10'b0100101111, 10'b0110010000, 10'b0111010111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
