/*
:name: sva_multiclock_flow_next_mixed
:description: a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_flow_next_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##1 @(posedge d) b |=> x ##1 y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010010111, 10'b0011000000, 10'b0010111111, 10'b0101111011, 10'b0011111010, 10'b0100101101,
      10'b0110101100, 10'b0001111111, 10'b0001101100, 10'b0100111101, 10'b0110111110, 10'b0101110111,
      10'b0001001011, 10'b0111001101, 10'b0101110011, 10'b0100100110, 10'b0110110000, 10'b0111101001,
      10'b0010100011, 10'b0011111010, 10'b0010010101, 10'b0011111101, 10'b0101101111, 10'b0011001010,
      10'b0100110101, 10'b0110101101, 10'b0001111111, 10'b0010011011, 10'b0001000011, 10'b0110111110,
      10'b0101111101, 10'b0011110000, 10'b0101001010, 10'b0011110110, 10'b0001011111, 10'b0101111010,
      10'b0111111110, 10'b0011110011, 10'b0111011101, 10'b0010101101, 10'b0010010100, 10'b0110110010,
      10'b0001111111, 10'b0101100100, 10'b0100001101, 10'b0110110110, 10'b0100111000, 10'b0100010110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
